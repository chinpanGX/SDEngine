#include "pch.h"
#include "EditorLink/EditorSession.h"

#include <charconv>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/TaskScheduler.h"
#include "Core/Thread.h"
#include "Core/TerminateHandler.h"
#include "EditorLink/PlayEntityEdits.h"
#include "EditorLink/PlayEntitySender.h"
#include "EditorLink/Protocol/ProtocolWriter.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/GameClock.h"
#include "Scene/PlayController.h"
#include "Scene/SceneManager.h"
#include "Scene/Scene.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // WriteProtocolJson / WriteSchemaJson が書く文字列から、ハッシュの欄を読む。
        std::string ReadHashField(const std::string& json_text, std::string_view key)
        {
            const auto document = nlohmann::json::parse(json_text);
            return document.at(std::string(key)).get<std::string>();
        }

        std::string_view ToString(HelloRejectCode code)
        {
            switch (code)
            {
            case HelloRejectCode::ProtocolMismatch:
                return "ProtocolMismatch";
            case HelloRejectCode::SchemaMismatch:
                return "SchemaMismatch";
            case HelloRejectCode::BadSession:
                return "BadSession";
            }
            return "Unknown";
        }
    }

    bool ApplySetTimeScale(Scene::GameClock& clock, const SetTimeScale& message)
    {
        if (!std::isfinite(message.time_scale))
        {
            return false;
        }
        clock.SetTimeScale(message.time_scale);
        return true;
    }

    bool ApplySetPlayState(Scene::PlayController& controller, const SetPlayState& message)
    {
        if (message.state == "stopped")
        {
            controller.SetState(Scene::PlayState::Stopped);
        }
        else if (message.state == "playing")
        {
            controller.SetState(Scene::PlayState::Playing);
        }
        else if (message.state == "paused")
        {
            // すでに Paused のときに、出していないコマ送りを消さない。
            if (controller.GetState() != Scene::PlayState::Paused)
            {
                controller.SetState(Scene::PlayState::Paused);
            }
            if (message.step_frame)
            {
                controller.RequestStep();
            }
        }
        else
        {
            return false;
        }
        return true;
    }

    std::string_view ToMessageString(Scene::PlayState state)
    {
        switch (state)
        {
        case Scene::PlayState::Stopped:
            return "stopped";
        case Scene::PlayState::Playing:
            return "playing";
        case Scene::PlayState::Paused:
            return "paused";
        }
        return "stopped";
    }

    Hello BuildHello(std::string_view session, int32_t pid)
    {
        Hello hello;
        hello.protocol_hash = ReadHashField(WriteProtocolJson(), "protocolHash");
        hello.schema_hash = ReadHashField(WriteEditorSchemaJson(), "schemaHash");
        hello.build = IS_DEBUG ? "Runtime (Debug)" : "Runtime (Release)";
        hello.pid = pid;
        hello.session = std::string(session);
        return hello;
    }

    std::optional<Endpoint> ParseEndpoint(std::string_view text)
    {
        const size_t separator = text.rfind(':');
        if (separator == std::string_view::npos || separator == 0 || separator + 1 >= text.size())
        {
            return std::nullopt;
        }
        const std::string_view port_text = text.substr(separator + 1);
        uint32_t port = 0;
        const auto [end, error] = std::from_chars(port_text.data(), port_text.data() + port_text.size(), port);
        if (error != std::errc() || end != port_text.data() + port_text.size() || port == 0 || port > 65535)
        {
            return std::nullopt;
        }
        return Endpoint{std::string(text.substr(0, separator)), static_cast<uint16_t>(port)};
    }

    EditorSession::EditorSession(std::unique_ptr<TcpConnection> connection) : connection(std::move(connection))
    {
        // どのスレッドから書いたログも、LogForwarder にためる。取り出して送るのはメインスレッドだけ（PumpLogs）。
        this->log_sink_handle = AddLogSink([this](const LogEntry& entry) { this->log_forwarder.Push(entry); });
    }

    EditorSession::~EditorSession()
    {
        // 心拍のスレッドを先に止める（このあとで connection を壊すため）。
        if (this->heartbeat_thread.joinable())
        {
            this->heartbeat_thread.request_stop();
            this->heartbeat_thread.join();
        }
        RemoveLogSink(this->log_sink_handle);
    }

    void EditorSession::StartHeartbeat(std::chrono::milliseconds interval)
    {
        if (this->heartbeat_thread.joinable())
        {
            return;
        }
        this->heartbeat_thread = StartThread("SD EditorLink heartbeat", [this, interval](std::stop_token stop_token) {
            std::mutex mutex;
            std::condition_variable_any wake;
            int32_t n = 0;
            while (!stop_token.stop_requested())
            {
                Heartbeat message;
                message.n = n++;
                message.frame_index = this->heartbeat_frame_index.load(std::memory_order_relaxed);
                message.busy = this->heartbeat_busy.load(std::memory_order_relaxed);
                if (const auto sent = this->Send(MakeEnvelope(message)); !sent && sent.error() == SendError::Closed)
                {
                    return;
                }
                std::unique_lock lock(mutex);
                wake.wait_for(lock, stop_token, interval, [] { return false; });
            }
        });
    }

    void EditorSession::SetHeartbeatFrameIndex(int32_t frame_index)
    {
        this->heartbeat_frame_index.store(frame_index, std::memory_order_relaxed);
    }

    void EditorSession::SetHeartbeatBusy(int32_t busy_milliseconds)
    {
        this->heartbeat_busy.store(busy_milliseconds, std::memory_order_relaxed);
    }

    uint32_t EditorSession::PumpLogs(std::chrono::steady_clock::time_point now)
    {
        LogForwardBatch batch = this->log_forwarder.TakeBatch(now);
        if (batch.entries.empty() && batch.dropped_count == 0)
        {
            return 0;
        }
        LogBatch message;
        message.entries.reserve(batch.entries.size() + 1);
        if (batch.dropped_count > 0)
        {
            // 捨てた分は、残った一番古い 1 件の前に入れる（時刻も同じにして、並びを崩さない）。
            LogEntryMessage dropped;
            dropped.level = "Warning";
            dropped.time = batch.entries.empty() ? std::chrono::duration_cast<std::chrono::milliseconds>(
                                                       std::chrono::system_clock::now().time_since_epoch())
                                                       .count()
                                                 : batch.entries.front().time;
            dropped.category = "Log";
            dropped.message = std::format("{} 件省略", batch.dropped_count);
            message.entries.push_back(std::move(dropped));
        }
        for (LogEntry& entry : batch.entries)
        {
            LogEntryMessage item;
            switch (entry.level)
            {
            case LogLevel::Info:
                item.level = "Info";
                break;
            case LogLevel::Warning:
                item.level = "Warning";
                break;
            case LogLevel::Error:
                item.level = "Error";
                break;
            }
            item.time = entry.time;
            item.category = std::move(entry.category);
            item.message = std::move(entry.message);
            item.file = std::move(entry.file);
            item.line = entry.line;
            item.asset = std::move(entry.asset);
            message.entries.push_back(std::move(item));
        }
        const auto count = static_cast<uint32_t>(message.entries.size());
        // 送れなかった分（切断など）は、ここでログに書くと次の束に入って増え続けるので、何もしない。
        static_cast<void>(this->SendLogBatch(message));
        return count;
    }

    Result<std::unique_ptr<EditorSession>> EditorSession::Connect(const Endpoint& endpoint, TcpConnectionLimits limits)
    {
        auto connection = TcpConnection::Connect(endpoint.host, endpoint.port, limits);
        if (!connection)
        {
            return std::unexpected(connection.error());
        }
        return std::unique_ptr<EditorSession>(new EditorSession(std::move(*connection)));
    }

    Result<std::unique_ptr<EditorSession>> EditorSession::ConnectWithRetry(const Endpoint& endpoint,
                                                                           std::chrono::milliseconds retry_for,
                                                                           std::chrono::milliseconds interval,
                                                                           TcpConnectionLimits limits)
    {
        const auto deadline = std::chrono::steady_clock::now() + retry_for;
        while (true)
        {
            auto session = Connect(endpoint, limits);
            if (session || std::chrono::steady_clock::now() + interval > deadline)
            {
                return session;
            }
            std::this_thread::sleep_for(interval);
        }
    }

    Result<void, SendError> EditorSession::Send(const Envelope& envelope)
    {
        return this->connection->Send(envelope.ToJson());
    }

    Result<void, SendError> EditorSession::SendHello(const Hello& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendInitProgress(const InitProgress& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendRuntimeReady(const RuntimeReady& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    void EditorSession::SetExitOnReject(bool value)
    {
        this->exit_on_reject = value;
    }

    uint32_t EditorSession::ProcessReceived(const std::function<void(const Envelope&)>& handler)
    {
        uint32_t handled = 0;
        while (auto message = this->connection->TryReceive())
        {
            const auto envelope = Envelope::Parse(*message);
            if (!envelope)
            {
                // 壊れたメッセージのあとの順序は信用できないので、残りも捨てて閉じる。
                LogError(std::format("[EditorLink] 受けたメッセージを読めない（{}）。接続を閉じる",
                                     static_cast<int32_t>(envelope.error())));
                this->connection->Abort();
                while (this->connection->TryReceive())
                {
                }
                break;
            }
            if (envelope->type == HelloAck::TYPE_NAME)
            {
                // つながった。これまでにためたログを、次の PumpLogs から送る。
                this->log_forwarder.MarkConnected();
            }
            if (envelope->type == HelloReject::TYPE_NAME)
            {
                this->HandleHelloReject(*envelope);
                ++handled;
                continue;
            }
            handler(*envelope);
            ++handled;
        }
        return handled;
    }

    CommandSummary EditorSession::ProcessCommands(Scene::Scene& scene,
                                                  const std::function<void(const Envelope&)>& other)
    {
        CommandSummary summary;
        summary.received = this->ProcessReceived([&](const Envelope& envelope) {
            try
            {
                if (envelope.kind == MessageKind::Command && SceneCommandApplier::IsDocumentCommand(envelope.type))
                {
                    if (const auto result = this->applier.Apply(scene, envelope); result)
                    {
                        ++summary.applied;
                    }
                    else
                    {
                        summary.rejected.push_back(result.error());
                    }
                }
                else if (this->play_controller && envelope.kind == MessageKind::Command &&
                         envelope.type == SetPlayState::TYPE_NAME)
                {
                    this->HandleSetPlayState(envelope);
                }
                else if (this->game_clock && envelope.kind == MessageKind::Command &&
                         envelope.type == SetTimeScale::TYPE_NAME)
                {
                    this->HandleSetTimeScale(envelope);
                }
                else if (envelope.kind == MessageKind::Query && envelope.type == DumpWorld::TYPE_NAME)
                {
                    this->AnswerDumpWorld(scene, envelope);
                }
                else if (envelope.kind == MessageKind::Command && envelope.type == EditPlayEntity::TYPE_NAME)
                {
                    this->HandleEditPlayEntity(scene, envelope);
                }
                else if (other)
                {
                    other(envelope);
                }
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                // 1 つの命令の失敗で、残りの処理を止めない。
                LogError(std::format("[EditorLink] {} の処理で例外が出た: {}", envelope.type,
                                     DescribeException(std::current_exception())));
                summary.rejected.push_back(Scene::SceneError::Internal);
            }
        });
        return summary;
    }

    CommandSummary EditorSession::ProcessCommands(SyncReceiver& receiver, int32_t frame_index,
                                                  const std::function<void(const Envelope&)>& other)
    {
        CommandSummary summary;
        std::vector<Envelope> dump_worlds;
        std::vector<Envelope> play_edits;
        summary.received = this->ProcessReceived([&](const Envelope& envelope) {
            try
            {
                if (receiver.Receive(envelope))
                {
                    return;
                }
                if (this->play_controller && envelope.kind == MessageKind::Command &&
                    envelope.type == SetPlayState::TYPE_NAME)
                {
                    this->HandleSetPlayState(envelope);
                }
                else if (this->game_clock && envelope.kind == MessageKind::Command &&
                         envelope.type == SetTimeScale::TYPE_NAME)
                {
                    this->HandleSetTimeScale(envelope);
                }
                else if (this->scene_manager && envelope.kind == MessageKind::Command &&
                         envelope.type == SetPlayScene::TYPE_NAME)
                {
                    this->HandleSetPlayScene(envelope);
                }
                else if (envelope.kind == MessageKind::Query && envelope.type == DumpWorld::TYPE_NAME)
                {
                    dump_worlds.push_back(envelope);
                }
                else if (envelope.kind == MessageKind::Command && envelope.type == EditPlayEntity::TYPE_NAME)
                {
                    play_edits.push_back(envelope);
                }
                else if (other)
                {
                    other(envelope);
                }
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                LogError(std::format("[EditorLink] {} の処理で例外が出た: {}", envelope.type,
                                     DescribeException(std::current_exception())));
            }
        });

        receiver.ApplyFrame(frame_index);
        for (const Envelope& reply : receiver.TakeOutgoing())
        {
            static_cast<void>(this->Send(reply));
        }
        // 同じフレームで停止と全体送りが届いたときに、編集中のシーンの値を変えないため、反映のあとに当てる。
        for (const Envelope& edit : play_edits)
        {
            this->HandleEditPlayEntity(receiver.GetScene(), edit);
        }
        for (const Envelope& query : dump_worlds)
        {
            this->AnswerDumpWorld(receiver.GetScene(), query);
        }
        return summary;
    }

    void EditorSession::SetPlayController(Scene::PlayController* controller)
    {
        this->play_controller = controller;
    }

    void EditorSession::SetGameClock(Scene::GameClock* clock)
    {
        this->game_clock = clock;
    }

    void EditorSession::SetSceneManager(Scene::SceneManager* manager)
    {
        this->scene_manager = manager;
    }

    void EditorSession::HandleSetPlayScene(const Envelope& envelope)
    {
        const auto message = ReadMessage<SetPlayScene>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] SetPlayScene を読めない。無視する");
            return;
        }
        // 空のパス（保存していないシーン）でも渡す。前の再生のパスを残さないため。
        this->scene_manager->SetStartScene(message->path, Scene::StartSceneContents::Captured);
    }

    void EditorSession::HandleSetTimeScale(const Envelope& envelope)
    {
        const auto message = ReadMessage<SetTimeScale>(envelope);
        if (!message || !ApplySetTimeScale(*this->game_clock, *message))
        {
            LogWarning("[EditorLink] SetTimeScale を読めない。無視する");
        }
    }

    void EditorSession::HandleSetPlayState(const Envelope& envelope)
    {
        const auto message = ReadMessage<SetPlayState>(envelope);
        if (!message || !ApplySetPlayState(*this->play_controller, *message))
        {
            LogWarning("[EditorLink] SetPlayState を読めない。無視する");
            return;
        }
        PlayStateChanged changed;
        changed.state = std::string(ToMessageString(this->play_controller->GetState()));
        changed.frame_index = static_cast<int32_t>(TaskScheduler::GetCurrent().GetFrameCount());
        if (const auto sent = this->Send(MakeEnvelope(changed)); !sent)
        {
            LogWarning("[EditorLink] PlayStateChanged を送れない");
        }
    }

    void EditorSession::HandleEditPlayEntity(Scene::Scene& scene, const Envelope& envelope)
    {
        const auto message = ReadMessage<EditPlayEntity>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] EditPlayEntity の本文を読めない");
            return;
        }
        // 再生の状態を持たない実行は、再生中にならない。
        ApplyPlayEntityEdit(scene, *message,
                            this->play_controller ? this->play_controller->GetState() : Scene::PlayState::Stopped);
    }

    void EditorSession::AnswerDumpWorld(Scene::Scene& scene, const Envelope& envelope)
    {
        DumpWorldResult result;
        const auto query = ReadMessage<DumpWorld>(envelope);
        if (query && query->guid.empty())
        {
            result.found = true;
            result.entity_count = static_cast<int32_t>(scene.GetEntityCount());
        }
        else if (query)
        {
            const auto guid = Guid::Parse(query->guid);
            const auto entity = guid ? scene.FindEntity(*guid) : std::nullopt;
            if (entity)
            {
                result.found = true;
                result.entity_count = static_cast<int32_t>(scene.GetEntityCount());
                result.components = CollectComponents(*entity);
            }
        }
        Envelope response = MakeEnvelope(result);
        response.corr = envelope.corr;
        response.ok = true;
        if (const auto sent = this->Send(response); !sent)
        {
            LogWarning("[EditorLink] DumpWorld の応答を送れない");
        }
    }

    Result<void, SendError> EditorSession::SendLogBatch(const LogBatch& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendAssetReloaded(const AssetReloaded& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendGameViewState(const GameViewState& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendStats(const Stats& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendGizmoBegin(const GizmoBegin& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendGizmoUpdate(const GizmoUpdate& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendGizmoEnd(const GizmoEnd& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendGizmoCancel(const GizmoCancel& message)
    {
        return this->Send(MakeEnvelope(message));
    }

    Result<void, SendError> EditorSession::SendPickResult(std::optional<int64_t> corr, const PickAtResult& message)
    {
        Envelope response = MakeEnvelope(message);
        response.corr = corr;
        response.ok = true;
        return this->Send(response);
    }

    Result<void, SendError> EditorSession::SendJson(std::string_view json)
    {
        return this->connection->Send(json);
    }

    void EditorSession::HandleHelloReject(const Envelope& envelope)
    {
        const auto reject = ReadMessage<HelloReject>(envelope);
        if (reject)
        {
            LogError(std::format("[EditorLink] エディタに接続を断られた（{}）: {}", ToString(reject->code),
                                 reject->message));
        }
        else
        {
            LogError("[EditorLink] エディタに接続を断られた（HelloReject の本文を読めない）");
        }
        // 断られたあとは、つなぎ直さない。後片付けをして終わるよう、main に頼む（--no-exit-on-disconnect
        // のときは頼まない）。
        this->connection->Abort();
        if (this->exit_on_reject)
        {
            this->exit_request = HELLO_REJECT_EXIT_CODE;
        }
    }

    std::optional<int32_t> EditorSession::GetExitRequest() const
    {
        return this->exit_request;
    }

    bool EditorSession::IsConnected() const
    {
        return this->connection->IsOpen();
    }
}

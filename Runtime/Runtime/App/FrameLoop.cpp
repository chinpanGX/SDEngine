#include "Runtime/App/FrameLoop.h"

#include <format>
#include <thread>

#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/FrameContent.h"
#include "Runtime/App/FrameSetup.h"
#include "Runtime/App/UiRecord.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/ScriptTimeOfDayFields.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/PlayState.h"

namespace SDEngine::App
{
    namespace
    {
        // オーバーレイの今の表示をエディタに知らせる。
        void SendDebugOverlayChanged(FrameContext& context)
        {
            if (context.connection.editor)
            {
                static_cast<void>(context.connection.editor->Send(EditorLink::MakeEnvelope(
                    EditorLink::DebugOverlayChanged{.visible = context.debug.debug_overlay.IsVisible()})));
            }
        }

        void DispatchEditorMessage(FrameContext& context, const EditorLink::Envelope& envelope)
        {
            EditorConnection& connection = context.connection;
            DebugTools& debug = context.debug;
            SceneViewTools& view_tools = context.view_tools;
            NoteEditorMessage(envelope, connection.editor_lifetime);
            if (envelope.type == EditorLink::DebugSetOverlay::TYPE_NAME)
            {
                const auto message = EditorLink::ReadMessage<EditorLink::DebugSetOverlay>(envelope);
                if (message && message->view_id == EditorLink::GAME_VIEW_ID)
                {
                    debug.debug_overlay.SetVisible(message->visible);
                    SendDebugOverlayChanged(context);
                }
            }
            debug.debug_service->HandleMessage(envelope);
            debug.render_graph_sender->HandleMessage(envelope);
            debug.frame_capture->HandleMessage(envelope);
            debug.pix_service->HandleMessage(envelope);
            if (view_tools.view_host)
            {
                view_tools.view_host->HandleMessage(envelope);
            }
            if (view_tools.game_host)
            {
                // 子ウィンドウが新しく付いたら、GameViewState を送り直す（パネルを後から開いた、付け直したとき）。
                const bool was_attached = view_tools.game_surface && view_tools.game_surface->IsAttached();
                view_tools.game_host->HandleMessage(envelope);
                if (!was_attached && view_tools.game_surface && view_tools.game_surface->IsAttached())
                {
                    view_tools.game_state_sent = false;
                }
            }
            if (view_tools.camera_service)
            {
                view_tools.camera_service->HandleMessage(envelope);
            }
            if (view_tools.picking)
            {
                view_tools.picking->HandleMessage(envelope);
            }
            if (view_tools.node_tree_service)
            {
                view_tools.node_tree_service->HandleMessage(envelope);
            }
            HandleAudioMessage(view_tools, envelope);
            HandleParticlePreviewMessage(view_tools, envelope);
            if (view_tools.gizmo)
            {
                const auto& back = context.ActiveSwapChain().GetCurrentBackBuffer();
                view_tools.gizmo->HandleMessage(envelope, MakeSceneViewCamera(view_tools.camera_service->GetCamera()),
                                                back.GetWidth(), back.GetHeight());
            }
        }

        std::optional<int32_t> RenderFrame(FrameContext& context, FrameClock::time_point frame_start)
        {
            GraphicsContext& graphics = context.graphics;
            RenderHardwareInterface::SwapChain& output = context.ActiveSwapChain();
            RenderHardwareInterface::Texture& back_buffer = output.GetCurrentBackBuffer();
            // GPU の差し替えを記録したフレームのコマンドを出し終えてから、エディタに知らせる（AssetReloaded）。
            context.reloaded_guids.clear();
            context.capture_in_flight = false;
            // 依頼があれば、このフレームのコマンドを記録する前に PIX のキャプチャを始める。
            graphics.pix_capture.OnFrameBegin();
            auto recorded = graphics.frames->BeginFrame();
            if (recorded)
            {
                if (const auto code = RecordFrame(context, graphics.frames->GetCommandList(), back_buffer))
                {
                    return code;
                }
                recorded = graphics.frames->EndFrame();
            }
            return FinishFrame(context, output, recorded, frame_start);
        }

        void UpdateStats(FrameContext& context, FrameClock::time_point frame_start)
        {
            DebugTools& debug = context.debug;
            GraphicsContext& graphics = context.graphics;
            // 「Render Graph」パネルの Pass timings。GpuTimer が読めた最新のフレームだけ足す
            // （同じ読み戻しは数えない）。
            debug.pass_timing_averager.AddFrame(graphics.gpu_timer->GetTimingsFrame(),
                                                graphics.gpu_timer->GetPassTimings(),
                                                graphics.gpu_timer->GetFrameMilliseconds());
            // CPU 時間は、メインループ 1 回の初めから Present を呼び終えるまで（Present の待ちを含む）。
            const std::chrono::duration<float, std::milli> cpu_time = FrameClock::now() - frame_start;
            const uint64_t timings_frame = graphics.gpu_timer->GetTimingsFrame();
            if (timings_frame != 0 && timings_frame > debug.last_gpu_timings_frame)
            {
                debug.last_gpu_timings_frame = timings_frame;
                debug.latest_gpu_milliseconds = static_cast<float>(graphics.gpu_timer->GetFrameMilliseconds());
                debug.has_gpu_milliseconds = true;
            }
            debug.frame_stats.AddFrame(
                {.cpu_milliseconds = cpu_time.count(), .gpu_milliseconds = debug.latest_gpu_milliseconds});
            if (debug.stats_sender)
            {
                debug.stats_sender->Update(
                    FrameClock::now(),
                    EditorLink::StatsSample{
                        .fps = debug.frame_stats.GetFps(),
                        .cpu_ms = debug.frame_stats.GetCpuMilliseconds(),
                        .gpu_ms = debug.has_gpu_milliseconds ? debug.frame_stats.GetGpuMilliseconds() : -1.0f,
                        .debug_layer_enabled = graphics.enable_debug_layer,
                        .debug_layer_error_count = static_cast<int32_t>(graphics.device->GetDebugErrorCount()),
                        .debug_layer_warning_count = static_cast<int32_t>(graphics.device->GetDebugWarningCount())});
            }
        }

        // 撮影の依頼があるあいだだけ描くか。描くフレームの数が時間（エディタの待ち時間、フレームレート）で変わると、
        // 時間方向にためる描画（TAA のジッタの位相、GI のキャッシュ、露出）の絵が、撮るたびに変わる。
        bool IsCaptureLockstep(const FrameContext& context)
        {
            return context.options.capture_lockstep && context.connection.editor && context.debug.frame_capture;
        }
    } // namespace

    std::optional<int32_t> RunFrameLoop(FrameContext& context)
    {
        while (context.graphics.window->PumpMessages() &&
               (context.options.frame_count == 0 || context.frame < context.options.frame_count))
        {
            const auto frame_start = FrameClock::now();
            if (context.connection.editor && ReceiveEditorCommands(context, frame_start))
            {
                break;
            }
            if (IsCaptureLockstep(context) && !context.debug.frame_capture->HasRequest())
            {
                // 描かないあいだも、Debug Layer のメッセージの数をエディタへ届ける（Stats
                // は描いたフレームの終わりにだけ送るため）。
                UpdateStats(context, frame_start);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            UpdateScene(context);
            context.previous_frame = frame_start;
            if (const auto code = RenderFrame(context, frame_start))
            {
                return code;
            }
            ++context.frame;
            if (context.debug.frame_capture)
            {
                context.debug.frame_capture->EndFrame();
            }
            if (context.connection.embedded && !context.view_tools.view_surface->IsAttached() &&
                !context.view_tools.game_surface->IsAttached())
            {
                // 描き先が無い（最上位の窓は隠れている）あいだは、空回りしない。
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        return std::nullopt;
    }

    bool ReceiveEditorCommands(FrameContext& context, FrameClock::time_point frame_start)
    {
        EditorConnection& connection = context.connection;
        SceneSource& scene = context.scene;
        SceneViewTools& view_tools = context.view_tools;
        DebugTools& debug = context.debug;
        connection.editor->SetHeartbeatFrameIndex(context.frame);
        // フレームの先頭で、ドキュメントの命令を Scene に反映する。ほかのメッセージの処理は、
        // メッセージを足すときに入れる。今は届いたことだけ残す。
        // 反映できなかった命令の ack と全体送り直しは、まだ無い。
        connection.editor->ProcessCommands(
            scene.sync_receiver, context.frame,
            [&context](const EditorLink::Envelope& envelope) { DispatchEditorMessage(context, envelope); });
        if (scene.fault_injector)
        {
            scene.fault_injector->Apply(scene.scene_holder.Get());
        }
        context.exit_request = connection.editor->GetExitRequest();
        if (context.exit_request)
        {
            return true;
        }
        if (const auto reason = connection.editor_lifetime.CheckExit(*connection.editor))
        {
            LogInfo(EditorLink::DescribeExitReason(*reason));
            return true;
        }
        // 大きさの変更は、フレームの先頭で最新の 1 つだけ使う。描き先を決める前に行う。
        if (view_tools.view_host)
        {
            view_tools.view_host->BeginFrame();
        }
        if (view_tools.game_host)
        {
            view_tools.game_host->BeginFrame();
        }
        // ためたログを送る（受信の処理のあと。10 Hz まで）。
        connection.editor->PumpLogs(frame_start);
        debug.debug_service->Update(frame_start);
        // 入力とカメラの操作を進める（ViewCamera は 10 Hz まで）。メッセージを処理したあと、描くより前。
        view_tools.camera_service->Update(std::chrono::duration<float>(frame_start - context.previous_frame).count(),
                                          frame_start);
        DeclareFrameStructure(debug.frame_graph, context.ActiveSwapChain().GetCurrentBackBuffer(),
                              view_tools.picking.has_value());
        debug.render_graph_sender->Update(debug.frame_graph);
        ApplyPipelineAssetChange(context);
        return false;
    }

    namespace
    {
        // 再生中の時刻をエディタへ返す（Inspector の表示だけに使う）。停止と一時停止では送らない。
        void SendPlayValues(FrameContext& context)
        {
            auto& sender = context.debug.play_values_sender;
            if (!sender)
            {
                return;
            }
            Scene::Scene& scene = context.scene.scene_holder.Get();
            if (context.scene.play_controller.GetState() != Scene::PlayState::Playing)
            {
                sender->Reset();
                return;
            }
            using namespace TimeOfDayFields;
            const auto clock = Scene::FindFirstWithComponent(scene, COMPONENT, context.debug.play_values_stack);
            if (const auto time = clock ? Scene::ReadFloatField(*clock, COMPONENT, TIME) : std::nullopt)
            {
                sender->Update(FrameClock::now(), clock->GetGuid(), *time);
            }
        }
    } // namespace

    void UpdateScene(FrameContext& context)
    {
        if (!context.connection.editor)
        {
            ApplyPipelineAssetChange(context);
        }
        SceneSource& scene = context.scene;
        // 段階の続きの再開と、システムの実行は SystemRunner
        // が段階の順に行う。シェーダの差し替えは、その前。
        TaskScheduler::GetCurrent().BeginFrame();
        context.graphics.hot_reload->Update();
        // コマ送りのフレームの経過時間（STEP_DELTA_SECONDS）は、SystemRunner が FrameAdvance::is_step で渡す。
        // Game View の入力を、再生中の入力に渡す。Scene View の入力とは別のキュー。
        if (context.view_tools.camera_service)
        {
            // Rendering Debugger のオーバーレイが Ctrl+Backspace と、ImGui が取った入力を先に抜く。
            DebugTools& debug = context.debug;
            if (debug.debug_overlay.FilterInput(context.view_tools.camera_service->DrainGameInput(),
                                                debug.overlay_play_input))
            {
                SendDebugOverlayChanged(context);
            }
            scene.play_input.collector.Collect(debug.overlay_play_input);
        }
        scene.gamepad_poller.Poll(scene.play_input.gamepads);
        scene.play_input.play_state = scene.play_controller.GetState();
        scene.UpdateSettings();
        UpdateUiScreenSize(context);
        const Scene::FrameAdvance advance = scene.play_controller.BeginFrame();
        context.render.volume_profile_files.BeginFrame(advance);
        UpdateParticlePreview(context.view_tools, scene.scene_holder.Get(), GetRenderExtractContext().selection,
                              scene.play_controller.GetState() == Scene::PlayState::Stopped,
                              IsCaptureLockstep(context) ? std::optional<float>(Scene::STEP_DELTA_SECONDS)
                                                         : std::nullopt);
        if (IsCaptureLockstep(context))
        {
            // 実時間の経過時間は撮るたびに違うので、露出の適応などが毎回同じになるように固定する。
            scene.system_runner->Run(scene.scene_holder.Get(), advance, Scene::STEP_DELTA_SECONDS, &scene.play_input);
        }
        else
        {
            scene.system_runner->Run(scene.scene_holder.Get(), advance, &scene.play_input);
        }
        SendTextInput(context);
        UpdateAudioServices(context.view_tools, EditorLink::AudioMeterService::Clock::now());
        // システムが頼んだ生成と削除は、すべての Update が終わったここで行う。描画の抽出とエディタへの値の送りが、
        // 同じフレームで新しいエンティティを見られるように、その前に置く。
        scene.scene_holder.Get().FlushEntityCommands(scene.prefab_source, scene.script_source);
        SendPlayValues(context);
        SendUiDrivenRects(context);
        // エディタのビューは、ECS のカメラではなく、Scene View のカメラで描く。
        // Game View は、上書きする前に抽出したメインカメラで描く。
        SceneViewTools& tools = context.view_tools;
        tools.game_camera = GetRenderExtractContext().scene.camera;
        if (context.connection.editor && tools.game_host)
        {
            const std::string& name = GetRenderExtractContext().scene.main_camera_name;
            // 毎フレームは比べるだけで、文字列を作らない。名前を写すのは、変わったときだけ。
            const std::string_view shown =
                tools.game_camera && tools.game_camera->is_main ? std::string_view(name) : std::string_view();
            const Scene::UiScreenSize screen = scene.scene_holder.Get().GetUiScreenSize();
            if (NeedsGameViewState(tools.game_state_sent, shown, tools.sent_main_camera_name, screen,
                                   tools.sent_ui_screen_size))
            {
                tools.sent_main_camera_name = shown;
                tools.sent_ui_screen_size = screen;
                tools.game_state_sent = true;
                static_cast<void>(context.connection.editor->SendGameViewState(
                    {.main_camera_name = tools.sent_main_camera_name,
                     .screen_width = static_cast<int32_t>(screen.width),
                     .screen_height = static_cast<int32_t>(screen.height)}));
            }
        }
        if (context.view_tools.camera_service && !context.render.gltf_mode)
        {
            GetRenderExtractContext().scene.camera = RenderPipeline::RenderCamera{
                .camera = MakeSceneViewCamera(context.view_tools.camera_service->GetCamera())};
        }
    }

    std::optional<int32_t> FinishFrame(FrameContext& context, RenderHardwareInterface::SwapChain& output,
                                       Result<void> recorded, FrameClock::time_point frame_start)
    {
        GraphicsContext& graphics = context.graphics;
        SceneViewTools& view_tools = context.view_tools;
        DebugTools& debug = context.debug;
        if (recorded)
        {
            recorded = output.Present();
            if (!recorded && view_tools.view_host && view_tools.view_surface->IsAttached())
            {
                // 埋め込みの描き先が使えなくなっても、ランタイムは止めない。エディタが ViewAttach を送り直す。
                LogError(std::format("子ウィンドウに Present できない: {}", DescribeHresult(recorded.error())));
                view_tools.view_host->ReportLost("PresentFailed");
                recorded = {};
            }
            if (view_tools.game_drawn && view_tools.game_host)
            {
                view_tools.game_drawn = false;
                const auto game_present = view_tools.game_surface->GetActiveSwapChain().Present();
                if (!game_present && view_tools.game_surface->IsAttached())
                {
                    LogError(std::format("Game View に Present できない: {}", DescribeHresult(game_present.error())));
                    view_tools.game_host->ReportLost("PresentFailed");
                }
            }
            if (recorded && context.connection.editor)
            {
                for (auto& guid : context.reloaded_guids)
                {
                    static_cast<void>(
                        context.connection.editor->SendAssetReloaded({.guid = std::move(guid), .kind = "Texture"}));
                }
            }
        }
        graphics.pix_capture.OnFrameEnd();
        if (debug.pix_service)
        {
            debug.pix_service->Update();
        }
        if (!recorded)
        {
            LogError(std::format("フレーム {} を描けない: {}", context.frame, DescribeHresult(recorded.error())));
            return 1;
        }
        if (debug.latency)
        {
            debug.latency->Poll(*graphics.frames);
        }
        if (context.capture_in_flight)
        {
            WriteCapturedFrame(*graphics.frames, *debug.capture_readback, *debug.frame_capture);
        }
        UpdateStats(context, frame_start);
        return std::nullopt;
    }
} // namespace SDEngine::App

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <vector>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <thread>

#include <windows.h>

#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Asset/TextureReloader.h"
#include "Asset/GltfImporter.h"
#include "Asset/ImageFile.h"
#include "Core/Assert.h"
#include "Core/DebugPanel.h"
#include "Core/FrameStats.h"
#include "Core/Log.h"
#include "Core/ProcessMemory.h"
#include "Core/TaskScheduler.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/TerminateHandler.h"
#include "Core/Window.h"
#include "EditorLink/ChildWindowSurface.h"
#include "EditorLink/DebugPanelService.h"
#include "RenderPipeline/Debug/DisplayStatsPanel.h"
#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"
#include "RenderPipeline/Debug/VolumeDebugPanel.h"
#include "EditorLink/EditorLifetime.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/RenderGraphSnapshotSender.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/Protocol/ProtocolWriter.h"
#include "EditorLink/FaultInjector.h"
#include "EditorLink/FrameCaptureService.h"
#include "EditorLink/PlayEntitySender.h"
#include "EditorLink/PlayHierarchySender.h"
#include "EditorLink/PixCaptureService.h"
#include "EditorLink/PlayerPrefsCommands.h"
#include "EditorLink/NodeTreeService.h"
#include "EditorLink/GizmoController.h"
#include "EditorLink/Picking.h"
#include "EditorLink/StatsSender.h"
#include "EditorLink/SelectionBounds.h"
#include "EditorLink/ViewCameraService.h"
#include "EditorLink/ViewHost.h"
#include "RenderPipeline/Volume/VolumeProfileDigest.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "Runtime/LatencyMeasurement.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/MemoryPanel.h"
#include "RenderGraph/PassTimingAverager.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/AgilitySdk.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/PipelineCache.h"
#include "RenderHardwareInterface/PixCapture.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderPipeline/EditorPasses/IdBufferPass.h"
#include "RenderPipeline/EditorPasses/PickReadback.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/GuidTextureTable.h"
#include "RenderPipeline/ShaderHotReload.h"
#include "Scene/GamepadPoller.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneHolder.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "Asset/MaterialLoader.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "Asset/RenderPipelineAssetLoader.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/EditorMeshRenderer.h"
#include "RenderPipeline/TextureUploader.h"
#include "Runtime/CommandLine.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ImageComparison.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/TestScenes.h"
#include "Runtime/VariantComparison.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/App/EditorConnection.h"

namespace SDEngine::App
{
    // メッセージを受けるたびに呼ぶ。終了の判定（Shutdown）は EditorLifetime が行う。
    void NoteEditorMessage(const SDEngine::EditorLink::Envelope& envelope,
                           SDEngine::EditorLink::EditorLifetime& editor_lifetime)
    {
        editor_lifetime.NoteMessage(envelope);
        SDEngine::LogInfo(std::format("エディタから受信: {}", envelope.type));
        SDEngine::EditorLink::HandlePlayerPrefsMessage(envelope);
        // 選択（SetSelection）は、選択アウトラインの対象として、描画データの取り出しに渡す。
        if (envelope.kind == SDEngine::EditorLink::MessageKind::Command &&
            envelope.type == SDEngine::EditorLink::SetSelection::TYPE_NAME)
        {
            const auto message = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::SetSelection>(envelope);
            if (!message)
            {
                SDEngine::LogWarning("[EditorLink] SetSelection の本文を読めない");
                return;
            }
            std::vector<SDEngine::Guid>& selection = SDEngine::GetRenderExtractContext().selection;
            selection.clear();
            for (const std::string& id : message->ids)
            {
                if (const auto guid = SDEngine::Guid::Parse(id))
                {
                    selection.push_back(*guid);
                }
            }
        }
    }

    // D3D12 もウィンドウも作らず、エディタとのやり取りだけを続ける（--null-render。統合テスト用）。
    // Shutdown、エディタの終了、切断（--no-exit-on-disconnect が無いとき）、--frames の数で終わる。
    int32_t RunNullRender(
        const SDEngine::CommandLineOptions& options, SDEngine::EditorLink::EditorSession& editor,
        SDEngine::EditorLink::EditorLifetime& editor_lifetime, SDEngine::Scene::SystemRunner& system_runner,
        SDEngine::Scene::SceneHolder& scene_holder, SDEngine::EditorLink::SyncReceiver& sync_receiver,
        std::optional<SDEngine::EditorLink::FaultInjector>& fault_injector,
        SDEngine::Scene::PlayController& play_controller, const SDEngine::Asset::AssetRegistry& asset_registry,
        const std::optional<std::filesystem::path>& project_directory, SDEngine::AudioClipLibrary* audio_clip_library,
        const SDEngine::Scene::SceneManager& scene_manager, const SDEngine::Asset::PrefabTextSource& prefab_source,
        const SDEngine::Asset::ScriptTypeSource& script_source)
    {
        ReportProgress(&editor, "Null", 100);
        if (options.init_delay_ms > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(options.init_delay_ms));
        }
        if (!editor.SendRuntimeReady({.adapter = "", .dxr_tier = "", .debug_layer = false, .agility_sdk = ""}))
        {
            SDEngine::LogError("RuntimeReady を送れない");
            return 1;
        }
        // GPU を使わないので、PIX のキャプチャは使えない。
        static_cast<void>(
            editor.Send(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::PixStatus{.available = false})));
        // ハングの検知の心拍。メインループの frameIndex を載せる。
        editor.StartHeartbeat();
        SDEngine::LogInfo("--null-render: GPU を使わずに待つ");

        using Clock = std::chrono::steady_clock;
        SDEngine::EditorLink::StatsSender stats_sender(
            [&editor](std::string_view json) { static_cast<void>(editor.SendJson(json)); });
        // Rendering Debugger。自己登録されたパネルを持ち、エディタとのやり取りを受け持つ。
        SDEngine::DebugPanels debug_panels;
        SDEngine::EditorLink::DebugPanelService debug_service(
            debug_panels,
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); });
        // Scene View のカメラ。GPU もウィンドウも要らないので、ここでも同じように動く（統合テスト）。
        // F の対象の箱を求めるため、メッシュの境界は、GPU に載せない ModelLibrary から引く。
        std::optional<SDEngine::ModelLibrary> models;
        models.emplace(asset_registry, project_directory.value_or(std::filesystem::path()));
        SDEngine::EditorLink::ViewCameraService camera_service(
            {.test_mode = options.test_mode},
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); },
            [&] { return ComputeEditorSelectionBounds(scene_holder, models ? &*models : nullptr); });
        SDEngine::EditorLink::AudioPreviewService audio_preview(
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); },
            system_runner.GetAudioOutput());
        SDEngine::EditorLink::AudioMeterService audio_meters(
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); },
            system_runner.GetAudioOutput());
        SDEngine::EditorLink::ParticlePreviewService particle_preview(
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); });
        SDEngine::EditorLink::AnimatorStateService animator_state(
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); },
            scene_holder, play_controller);
        SDEngine::EditorLink::PlayHierarchySender play_hierarchy(
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); });
        SDEngine::EditorLink::PlayEntitySender play_entity(
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); });
        SDEngine::TaskScheduler& scheduler = SDEngine::TaskScheduler::GetCurrent();
        uint32_t frame = 0;
        Clock::time_point previous_frame = Clock::now();
        SDEngine::Scene::PlayInput play_input;
        SDEngine::Scene::GamepadPoller gamepad_poller;
        while (options.frame_count == 0 || frame < options.frame_count)
        {
            editor.SetHeartbeatFrameIndex(static_cast<int32_t>(frame));
            editor.ProcessCommands(sync_receiver, static_cast<int32_t>(frame),
                                   [&](const SDEngine::EditorLink::Envelope& envelope) {
                                       NoteEditorMessage(envelope, editor_lifetime);
                                       debug_service.HandleMessage(envelope);
                                       camera_service.HandleMessage(envelope);
                                       audio_preview.HandleMessage(envelope);
                                       audio_meters.HandleMessage(envelope);
                                       particle_preview.HandleMessage(envelope);
                                       animator_state.HandleMessage(envelope);
                                   });
            if (fault_injector)
            {
                fault_injector->Apply(scene_holder.Get());
            }
            if (const auto exit_request = editor.GetExitRequest())
            {
                return *exit_request;
            }
            if (const auto reason = editor_lifetime.CheckExit(editor))
            {
                SDEngine::LogInfo(SDEngine::EditorLink::DescribeExitReason(*reason));
                break;
            }
            // ためたログを送る（受信の処理のあと。10 Hz まで）。
            editor.PumpLogs(Clock::now());
            debug_service.Update(Clock::now());
            const Clock::time_point now = Clock::now();
            camera_service.Update(std::chrono::duration<float>(now - previous_frame).count(), now);
            previous_frame = now;
            scheduler.BeginFrame();
            // Game View の入力（InjectInput）を、再生中の入力に渡す。
            play_input.collector.Collect(camera_service.DrainGameInput());
            gamepad_poller.Poll(play_input.gamepads);
            play_input.play_state = play_controller.GetState();
            if (audio_clip_library != nullptr)
            {
                // ファイルの見張りが無いので、変わった GUID は渡さない。
                audio_clip_library->Update({});
            }
            const SDEngine::Scene::FrameAdvance advance = play_controller.BeginFrame();
            // システムを回す前に呼ぶ。再生を始めたフレームに、試し再生の粒を残さないため。
            particle_preview.Update(scene_holder.Get(), SDEngine::GetRenderExtractContext().selection,
                                    play_controller.GetState() == SDEngine::Scene::PlayState::Stopped, Clock::now());
            system_runner.Run(scene_holder.Get(), advance, &play_input);
            // システムが頼んだ生成と削除を済ませてから送る。同じフレームで作ったものを、Hierarchy に出すため。
            scene_holder.Get().FlushEntityCommands(prefab_source, script_source);
            play_hierarchy.Update(Clock::now(), scene_holder.Get(), scene_manager, play_controller.GetState());
            play_entity.Update(Clock::now(), scene_holder.Get(), SDEngine::GetRenderExtractContext().selection,
                               play_controller.GetState());
            audio_preview.Update();
            audio_meters.Update(Clock::now());
            animator_state.Update(Clock::now());
            stats_sender.Update(Clock::now(), SDEngine::EditorLink::StatsSample{});
            ++frame;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return 0;
    }

    Result<std::unique_ptr<EditorConnection>, int32_t> EditorConnection::Create(const CommandLineOptions& options,
                                                                                SceneSource& scene)
    {
        auto created = std::make_unique<EditorConnection>(options.editor_pid, !options.no_exit_on_disconnect);
        EditorConnection& connection = *created;
        if (!options.editor_endpoint)
        {
            return created;
        }
        auto connected = EditorLink::EditorSession::ConnectWithRetry(
            *options.editor_endpoint, std::chrono::seconds(options.connect_retry_seconds));
        if (!connected)
        {
            LogError(std::format("エディタにつなげない: {}", DescribeHresult(connected.error())));
            return std::unexpected(1);
        }
        connection.editor = std::move(*connected);
        connection.editor->SetExitOnReject(!options.no_exit_on_disconnect);
        scene.play_controller.SetState(Scene::PlayState::Stopped);
        connection.editor->SetPlayController(&scene.play_controller);
        connection.editor->SetSceneManager(&scene.scene_manager);
        scene.sync_receiver.SetSceneManager(&scene.scene_manager);
        connection.editor->SetGameClock(&scene.system_runner->GetGameClock());
        LogInfo(std::format("エディタにつないだ: {}:{}", options.editor_endpoint->host, options.editor_endpoint->port));
        if (!connection.editor->SendHello(EditorLink::BuildHello(options.session, GetCurrentProcessId())))
        {
            LogError("Hello を送れない");
            return std::unexpected(1);
        }
        if (options.null_render)
        {
            return std::unexpected(RunNullRender(
                options, *connection.editor, connection.editor_lifetime, *scene.system_runner, scene.scene_holder,
                scene.sync_receiver, scene.fault_injector, scene.play_controller, scene.asset_registry,
                scene.project_directory, scene.audio_clip_library ? &*scene.audio_clip_library : nullptr,
                scene.scene_manager, scene.prefab_source, scene.script_source));
        }
        ReportProgress(connection.editor.get(), "Window", 10);
        return created;
    }
} // namespace SDEngine::App

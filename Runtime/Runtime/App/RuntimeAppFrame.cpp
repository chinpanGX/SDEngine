#include "Runtime/App/RuntimeApp.h"

#include <format>
#include <thread>

#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/EditorConnection.h"
#include "Runtime/App/FrameSetup.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/RenderExtractSystem.h"

namespace SDEngine::App
{
    std::optional<int32_t> RuntimeApp::RunLoop()
    {
        while (graphics.window->PumpMessages() && (options.frame_count == 0 || frame < options.frame_count))
        {
            const auto frame_start = Clock::now();
            if (connection.editor && ProcessEditor(frame_start))
            {
                break;
            }
            ApplyPipelineAssetChange();
            // 段階の続きの再開と、システムの実行は SystemRunner
            // が段階の順に行う。シェーダの差し替えは、その前（D-ENG-55）。
            TaskScheduler::GetCurrent().BeginFrame();
            graphics.hot_reload->Update();
            // コマ送りのフレームの経過時間（STEP_DELTA_SECONDS）は、SystemRunner が FrameAdvance::is_step で渡す。
            scene.system_runner->Run(scene.scene_holder.Get(), scene.play_controller.BeginFrame());
            previous_frame = frame_start;
            // エディタのビューは、ECS のカメラではなく、Scene View のカメラで描く（FR-SV-03）。
            if (view_tools.camera_service && !render.gltf_mode)
            {
                GetRenderExtractContext().scene.camera =
                    RenderPipeline::RenderCamera{.camera = MakeSceneViewCamera(view_tools.camera_service->GetCamera())};
            }
            if (const auto code = RenderFrame(frame_start))
            {
                return code;
            }
            UpdateStats(frame_start);
            ++frame;
            if (connection.embedded && !view_tools.view_surface->IsAttached())
            {
                // 描き先が無い（最上位の窓は隠れている）あいだは、空回りしない。
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        return std::nullopt;
    }

    bool RuntimeApp::ProcessEditor(Clock::time_point frame_start)
    {
        connection.editor->SetHeartbeatFrameIndex(frame);
        // フレームの先頭で、ドキュメントの命令を Scene に反映する（Q-EDT-03）。ほかのメッセージの処理は、
        // メッセージを足す要件（FR-EDT-13 以降）が入れる。今は届いたことだけ残す。
        // 反映できなかった命令の ack と全体送り直しは FR-EDT-14。
        connection.editor->ProcessCommands(scene.sync_receiver, frame, [this](const EditorLink::Envelope& envelope) {
            DispatchEditorMessage(envelope);
        });
        if (scene.fault_injector)
        {
            scene.fault_injector->Apply(scene.scene_holder.Get());
        }
        exit_request = connection.editor->GetExitRequest();
        if (exit_request)
        {
            return true;
        }
        if (const auto reason = connection.editor_lifetime.CheckExit(*connection.editor))
        {
            LogInfo(EditorLink::DescribeExitReason(*reason));
            return true;
        }
        // 大きさの変更は、フレームの先頭で最新の 1 つだけ使う（Q-VP-03）。描き先を決める前に行う。
        if (view_tools.view_host)
        {
            view_tools.view_host->BeginFrame();
        }
        // ためたログを送る（受信の処理のあと。10 Hz まで。FR-EDT-12）。
        connection.editor->PumpLogs(frame_start);
        debug.debug_service->Update(frame_start);
        // 入力とカメラの操作を進める（ViewCamera は 10 Hz まで）。メッセージを処理したあと、描くより前。
        view_tools.camera_service->Update(std::chrono::duration<float>(frame_start - previous_frame).count(),
                                          frame_start);
        DeclareFrameStructure(debug.frame_graph, ActiveSwapChain().GetCurrentBackBuffer(),
                              view_tools.picking.has_value());
        debug.render_graph_sender->Update(debug.frame_graph);
        return false;
    }

    void RuntimeApp::DispatchEditorMessage(const EditorLink::Envelope& envelope)
    {
        NoteEditorMessage(envelope, connection.editor_lifetime);
        debug.debug_service->HandleMessage(envelope);
        debug.render_graph_sender->HandleMessage(envelope);
        debug.frame_capture->HandleMessage(envelope);
        debug.pix_service->HandleMessage(envelope);
        if (view_tools.view_host)
        {
            view_tools.view_host->HandleMessage(envelope);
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
        if (view_tools.gizmo)
        {
            const auto& back = ActiveSwapChain().GetCurrentBackBuffer();
            view_tools.gizmo->HandleMessage(envelope, MakeSceneViewCamera(view_tools.camera_service->GetCamera()),
                                            back.GetWidth(), back.GetHeight());
        }
    }

    void RuntimeApp::ApplyPipelineAssetChange()
    {
        // Render Pipeline Asset が編集で変わっていたら（DocPatch / DocSet。FR-INS-09）、動きにつながっている
        // Shadows と Default Volume Profile を入れ直す。
        if (scene.render_pipeline_asset.GetRevision() != scene.applied_pipeline_revision)
        {
            scene.applied_pipeline_revision = scene.render_pipeline_asset.GetRevision();
            ReloadDefaultVolumeProfile();
            if (render.scene_view && render.scene_view->deferred)
            {
                const auto applied = render.scene_view->deferred->SetShadowSettings(
                    *graphics.device, scene.render_pipeline_asset.GetShadowSettings());
                if (!applied)
                {
                    LogError(std::format("影の設定を反映できない: {}", DescribeHresult(applied.error())));
                }
            }
        }
    }

    std::optional<int32_t> RuntimeApp::RenderFrame(Clock::time_point)
    {
        RenderHardwareInterface::SwapChain& output = ActiveSwapChain();
        RenderHardwareInterface::Texture& back_buffer = output.GetCurrentBackBuffer();
        // GPU の差し替えを記録したフレームのコマンドを出し終えてから、エディタに知らせる（AssetReloaded）。
        reloaded_guids.clear();
        capture_in_flight = false;
        // 依頼があれば、このフレームのコマンドを記録する前に PIX のキャプチャを始める（FR-DBG-08）。
        graphics.pix_capture.OnFrameBegin();
        auto recorded = graphics.frames->BeginFrame();
        if (recorded)
        {
            if (const auto code = RecordCommands(graphics.frames->GetCommandList(), back_buffer))
            {
                return code;
            }
            recorded = graphics.frames->EndFrame();
        }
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
            if (recorded && connection.editor)
            {
                for (auto& guid : reloaded_guids)
                {
                    static_cast<void>(
                        connection.editor->SendAssetReloaded({.guid = std::move(guid), .kind = "Texture"}));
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
            LogError(std::format("フレーム {} を描けない: {}", frame, DescribeHresult(recorded.error())));
            return 1;
        }
        if (debug.latency)
        {
            debug.latency->Poll(*graphics.frames);
        }
        if (capture_in_flight)
        {
            WriteCapturedFrame(*graphics.frames, *debug.capture_readback, *debug.frame_capture);
        }
        return std::nullopt;
    }

    void RuntimeApp::UpdateStats(Clock::time_point frame_start)
    {
        // 「Render Graph」パネルの Pass timings（FR-DBG-03）。GpuTimer が読めた最新のフレームだけ足す
        // （同じ読み戻しは数えない）。
        debug.pass_timing_averager.AddFrame(graphics.gpu_timer->GetTimingsFrame(), graphics.gpu_timer->GetPassTimings(),
                                            graphics.gpu_timer->GetFrameMilliseconds());
        // CPU 時間は、メインループ 1 回の初めから Present を呼び終えるまで（Present の待ちを含む。FR-DBG-02）。
        const std::chrono::duration<float, std::milli> cpu_time = Clock::now() - frame_start;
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
                Clock::now(),
                EditorLink::StatsSample{
                    .fps = debug.frame_stats.GetFps(),
                    .cpu_ms = debug.frame_stats.GetCpuMilliseconds(),
                    .gpu_ms = debug.has_gpu_milliseconds ? debug.frame_stats.GetGpuMilliseconds() : -1.0f,
                    .debug_layer_enabled = graphics.enable_debug_layer,
                    .debug_layer_error_count = static_cast<int32_t>(graphics.device->GetDebugErrorCount())});
        }
    }
} // namespace SDEngine::App

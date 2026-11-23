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
        while (window->PumpMessages() && (options.frame_count == 0 || frame < options.frame_count))
        {
            const auto frame_start = Clock::now();
            if (editor && ProcessEditor(frame_start))
            {
                break;
            }
            ApplyPipelineAssetChange();
            // 段階の続きの再開と、システムの実行は SystemRunner
            // が段階の順に行う。シェーダの差し替えは、その前（D-ENG-55）。
            TaskScheduler::GetCurrent().BeginFrame();
            hot_reload->Update();
            // コマ送りのフレームの経過時間（STEP_DELTA_SECONDS）は、SystemRunner が FrameAdvance::is_step で渡す。
            system_runner->Run(scene_holder.Get(), play_controller.BeginFrame());
            previous_frame = frame_start;
            // エディタのビューは、ECS のカメラではなく、Scene View のカメラで描く（FR-SV-03）。
            if (camera_service && !gltf_mode)
            {
                GetRenderExtractContext().scene.camera =
                    RenderPipeline::RenderCamera{.camera = MakeSceneViewCamera(camera_service->GetCamera())};
            }
            if (const auto code = RenderFrame(frame_start))
            {
                return code;
            }
            UpdateStats(frame_start);
            ++frame;
            if (embedded && !view_surface->IsAttached())
            {
                // 描き先が無い（最上位の窓は隠れている）あいだは、空回りしない。
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        return std::nullopt;
    }

    bool RuntimeApp::ProcessEditor(Clock::time_point frame_start)
    {
        editor->SetHeartbeatFrameIndex(frame);
        // フレームの先頭で、ドキュメントの命令を Scene に反映する（Q-EDT-03）。ほかのメッセージの処理は、
        // メッセージを足す要件（FR-EDT-13 以降）が入れる。今は届いたことだけ残す。
        // 反映できなかった命令の ack と全体送り直しは FR-EDT-14。
        editor->ProcessCommands(sync_receiver, frame,
                                [this](const EditorLink::Envelope& envelope) { DispatchEditorMessage(envelope); });
        if (fault_injector)
        {
            fault_injector->Apply(scene_holder.Get());
        }
        exit_request = editor->GetExitRequest();
        if (exit_request)
        {
            return true;
        }
        if (const auto reason = editor_lifetime.CheckExit(*editor))
        {
            LogInfo(EditorLink::DescribeExitReason(*reason));
            return true;
        }
        // 大きさの変更は、フレームの先頭で最新の 1 つだけ使う（Q-VP-03）。描き先を決める前に行う。
        if (view_host)
        {
            view_host->BeginFrame();
        }
        // ためたログを送る（受信の処理のあと。10 Hz まで。FR-EDT-12）。
        editor->PumpLogs(frame_start);
        debug_service->Update(frame_start);
        // 入力とカメラの操作を進める（ViewCamera は 10 Hz まで）。メッセージを処理したあと、描くより前。
        camera_service->Update(std::chrono::duration<float>(frame_start - previous_frame).count(), frame_start);
        DeclareFrameStructure(frame_graph, ActiveSwapChain().GetCurrentBackBuffer(), picking.has_value());
        render_graph_sender->Update(frame_graph);
        return false;
    }

    void RuntimeApp::DispatchEditorMessage(const EditorLink::Envelope& envelope)
    {
        NoteEditorMessage(envelope, editor_lifetime);
        debug_service->HandleMessage(envelope);
        render_graph_sender->HandleMessage(envelope);
        frame_capture->HandleMessage(envelope);
        pix_service->HandleMessage(envelope);
        if (view_host)
        {
            view_host->HandleMessage(envelope);
        }
        if (camera_service)
        {
            camera_service->HandleMessage(envelope);
        }
        if (picking)
        {
            picking->HandleMessage(envelope);
        }
        if (node_tree_service)
        {
            node_tree_service->HandleMessage(envelope);
        }
        if (gizmo)
        {
            const auto& back = ActiveSwapChain().GetCurrentBackBuffer();
            gizmo->HandleMessage(envelope, MakeSceneViewCamera(camera_service->GetCamera()), back.GetWidth(),
                                 back.GetHeight());
        }
    }

    void RuntimeApp::ApplyPipelineAssetChange()
    {
        // Render Pipeline Asset が編集で変わっていたら（DocPatch / DocSet。FR-INS-09）、動きにつながっている
        // Shadows と Default Volume Profile を入れ直す。
        if (render_pipeline_asset.GetRevision() != applied_pipeline_revision)
        {
            applied_pipeline_revision = render_pipeline_asset.GetRevision();
            ReloadDefaultVolumeProfile();
            if (scene_view && scene_view->deferred)
            {
                const auto applied =
                    scene_view->deferred->SetShadowSettings(*device, render_pipeline_asset.GetShadowSettings());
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
        pix_capture.OnFrameBegin();
        auto recorded = frames->BeginFrame();
        if (recorded)
        {
            if (const auto code = RecordCommands(frames->GetCommandList(), back_buffer))
            {
                return code;
            }
            recorded = frames->EndFrame();
        }
        if (recorded)
        {
            recorded = output.Present();
            if (!recorded && view_host && view_surface->IsAttached())
            {
                // 埋め込みの描き先が使えなくなっても、ランタイムは止めない。エディタが ViewAttach を送り直す。
                LogError(std::format("子ウィンドウに Present できない: {}", DescribeHresult(recorded.error())));
                view_host->ReportLost("PresentFailed");
                recorded = {};
            }
            if (recorded && editor)
            {
                for (auto& guid : reloaded_guids)
                {
                    static_cast<void>(editor->SendAssetReloaded({.guid = std::move(guid), .kind = "Texture"}));
                }
            }
        }
        pix_capture.OnFrameEnd();
        if (pix_service)
        {
            pix_service->Update();
        }
        if (!recorded)
        {
            LogError(std::format("フレーム {} を描けない: {}", frame, DescribeHresult(recorded.error())));
            return 1;
        }
        if (latency)
        {
            latency->Poll(*frames);
        }
        if (capture_in_flight)
        {
            WriteCapturedFrame(*frames, *capture_readback, *frame_capture);
        }
        return std::nullopt;
    }

    void RuntimeApp::UpdateStats(Clock::time_point frame_start)
    {
        // 「Render Graph」パネルの Pass timings（FR-DBG-03）。GpuTimer が読めた最新のフレームだけ足す
        // （同じ読み戻しは数えない）。
        pass_timing_averager.AddFrame(gpu_timer->GetTimingsFrame(), gpu_timer->GetPassTimings(),
                                      gpu_timer->GetFrameMilliseconds());
        // CPU 時間は、メインループ 1 回の初めから Present を呼び終えるまで（Present の待ちを含む。FR-DBG-02）。
        const std::chrono::duration<float, std::milli> cpu_time = Clock::now() - frame_start;
        const uint64_t timings_frame = gpu_timer->GetTimingsFrame();
        if (timings_frame != 0 && timings_frame > last_gpu_timings_frame)
        {
            last_gpu_timings_frame = timings_frame;
            latest_gpu_milliseconds = static_cast<float>(gpu_timer->GetFrameMilliseconds());
            has_gpu_milliseconds = true;
        }
        frame_stats.AddFrame({.cpu_milliseconds = cpu_time.count(), .gpu_milliseconds = latest_gpu_milliseconds});
        if (stats_sender)
        {
            stats_sender->Update(
                Clock::now(),
                EditorLink::StatsSample{.fps = frame_stats.GetFps(),
                                        .cpu_ms = frame_stats.GetCpuMilliseconds(),
                                        .gpu_ms = has_gpu_milliseconds ? frame_stats.GetGpuMilliseconds() : -1.0f,
                                        .debug_layer_enabled = enable_debug_layer,
                                        .debug_layer_error_count = static_cast<int32_t>(device->GetDebugErrorCount())});
        }
    }
} // namespace SDEngine::App

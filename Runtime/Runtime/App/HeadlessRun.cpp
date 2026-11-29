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
#include "EditorLink/PixCaptureService.h"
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
#include "Scene/PlayController.h"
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
#include "Runtime/DemoRunStats.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ImageComparison.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/TestScenes.h"
#include "Runtime/VariantComparison.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/App/HeadlessRun.h"

namespace SDEngine::App
{
    // モデルの箱がちょうど入る位置から、中心を見るカメラ（Z の手前から、少し上を見下ろす）。
    SDEngine::RenderPipeline::Camera MakeCameraFor(const SDEngine::Bounds& bounds)
    {
        if (bounds.IsEmpty())
        {
            return {};
        }
        const SDEngine::Float3 center = {(bounds.min.x + bounds.max.x) / 2, (bounds.min.y + bounds.max.y) / 2,
                                         (bounds.min.z + bounds.max.z) / 2};
        const float dx = bounds.max.x - bounds.min.x;
        const float dy = bounds.max.y - bounds.min.y;
        const float dz = bounds.max.z - bounds.min.z;
        const float radius = std::max(0.001f, std::sqrt(dx * dx + dy * dy + dz * dz) / 2);
        SDEngine::RenderPipeline::Camera camera = SDEngine::RenderPipeline::Camera::LookAt(
            {center.x, center.y + radius * 0.3f, center.z - radius * 1.5f}, center, {0, 1, 0});
        camera.near_plane = radius * 0.01f;
        camera.far_plane = radius * 10;
        return camera;
    }

    // 通し再生の、隣り合うフレームの平均輝度の差の許容値を tolerances.json から読む。
    // 読めないときは理由を返す（判定を黙って既定値で通さない）。
    std::expected<float, std::string> ReadDemoFlickerTolerance()
    {
        const std::filesystem::path path = SDEngine::GetTestDataDirectory().parent_path() / "tolerances.json";
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
        {
            return std::unexpected("tolerances.json を開けない: " + path.string());
        }
        const nlohmann::json json = nlohmann::json::parse(stream, nullptr, false);
        if (json.is_discarded())
        {
            return std::unexpected("tolerances.json を JSON として読めない: " + path.string());
        }
        const auto found = json.find("demo_flicker_max_luminance_delta");
        if (found == json.end() || !found->is_object() || !found->contains("value") || !found->at("value").is_number())
        {
            return std::unexpected(std::string("tolerances.json に demo_flicker_max_luminance_delta.value が無い"));
        }
        return found->at("value").get<float>();
    }

    // --pass-timings の JSON を書く。パスごとの平均、合計、フレームの差、比、アダプタ名、判定。
    // 判定の種類を返す。書けないときは nullopt。
    std::optional<SDEngine::RenderGraph::JudgeKind> WritePassTimings(const std::filesystem::path& path,
                                                                     const SDEngine::PassTimingCapture& capture,
                                                                     const std::string& adapter_name,
                                                                     const SDEngine::TestSceneRequest& request,
                                                                     uint32_t debug_layer_messages)
    {
        namespace Rg = SDEngine::RenderGraph;
        if (capture.result.passes.empty())
        {
            SDEngine::LogError("このテストシーンは Render Graph のパスで描いていないので、パスの時間を測れない");
            return std::nullopt;
        }
        const Rg::JudgeResult judged = Rg::JudgePassTimings(capture.result, adapter_name);
        double total = 0.0;
        nlohmann::json passes = nlohmann::json::array();
        for (const Rg::PassTimingAverage& pass : capture.result.passes)
        {
            passes.push_back(
                {{"name", pass.name}, {"average_ms", pass.average_milliseconds}, {"culled", pass.is_culled}});
            total += pass.is_culled ? 0.0 : pass.average_milliseconds;
        }
        // Reflection Probe の撮影（面のパスと Prefilter）。判定の合計には入れない。
        nlohmann::json capture_passes = nlohmann::json::array();
        for (const Rg::PassTiming& pass : capture.capture_passes)
        {
            capture_passes.push_back({{"name", pass.name}, {"total_ms", pass.milliseconds}});
        }
        const double frame = capture.result.frame_milliseconds;
        const char* const result_name = judged.kind == Rg::JudgeKind::Pass   ? "pass"
                                        : judged.kind == Rg::JudgeKind::Skip ? "skip"
                                                                             : "fail";
        const nlohmann::json json = {{"result", result_name},
                                     {"reason", judged.reason},
                                     {"adapter", adapter_name},
                                     {"width", capture.width},
                                     {"height", capture.height},
                                     {"frames", request.frame_count},
                                     {"discarded_frames", capture.discard_frames},
                                     {"sample_count", capture.sample_count},
                                     {"passes", passes},
                                     {"capture_passes", capture_passes},
                                     {"total_ms", total},
                                     {"frame_ms", frame},
                                     {"ratio", frame > 0.0 ? total / frame : 0.0},
                                     {"debug_layer_messages", debug_layer_messages}};
        if (!WriteBinaryFile(path, json.dump(2) + "\n"))
        {
            return std::nullopt;
        }
        SDEngine::LogInfo(std::format("パスの時間（{}）: {}", result_name, judged.reason));
        return judged.kind;
    }

    // 窓もスワップチェーンも作らず、テストシーンを描画先のテクスチャに描く。無人でも止まらない。
    int32_t RunHeadless(const SDEngine::CommandLineOptions& options)
    {
        const auto scene = SDEngine::FindTestScene(*options.scene);
        if (!scene)
        {
            SDEngine::LogError(std::format("知らないテストシーン: {}", *options.scene));
            return SDEngine::ExitCode::BAD_ARGUMENTS;
        }

        // PIX の DLL は、D3D12 のデバイスを作る前に読み込む。
        SDEngine::RenderHardwareInterface::PixCapture pix_capture;
        if (options.pix)
        {
            pix_capture.LoadCapturer();
        }
        const bool enable_debug_layer = SDEngine::IS_DEBUG || options.debug_layer;
        auto device = SDEngine::RenderHardwareInterface::Device::Create(
            {.enable_debug_layer = enable_debug_layer, .enable_gpu_based_validation = options.gpu_validation});
        if (!device)
        {
            SDEngine::LogError(std::format("D3D12 のデバイスを作れない: {}", DescribeHresult(device.error())));
            return SDEngine::ExitCode::FAIL;
        }
        SDEngine::LogInfo(std::format("Debug Layer: {}、GPU-Based Validation: {}", enable_debug_layer ? "有効" : "無効",
                                      options.gpu_validation ? "有効" : "無効"));

        if (options.data_dir)
        {
            SDEngine::SetTestDataDirectory(*options.data_dir);
        }
        const uint32_t frame_count = std::max(options.frame_count, 1u);
        SDEngine::PassTimingCapture pass_timings;
        SDEngine::TestSceneRequest request{.frame_count = frame_count};
        request.scene_file = options.scene_file;
        request.editor_overlay = options.editor_overlay;
        request.draw_mode = options.draw_mode;
        request.debug_view_mode = options.debug_view_mode;
        request.selection = options.overlay_selection;
        request.asset_roots = options.asset_roots;
        request.animation_time = options.animation_time;
        request.play = options.play;
        request.fixed_delta = options.fixed_delta;
        SDEngine::DemoRunStats demo_run_stats;
        if (options.day_length)
        {
            request.day_length = static_cast<float>(*options.day_length);
        }
        if (options.frame_stats_path)
        {
            request.demo_run_stats = &demo_run_stats;
        }
        request.camera_motion = options.camera_motion;
        request.capture_motion_vectors = options.capture_texture == "MotionVectors";
        if (options.resolution)
        {
            request.width = options.resolution->width;
            request.height = options.resolution->height;
        }
        if (options.pass_timings_path)
        {
            // 最初の 120 フレームを捨て、続く 60 フレームを平均する。
            if (frame_count <= pass_timings.discard_frames)
            {
                SDEngine::LogError(
                    std::format("--pass-timings には --frames を {} より大きくする", pass_timings.discard_frames));
                return SDEngine::ExitCode::BAD_ARGUMENTS;
            }
            request.pass_timings = &pass_timings;
        }
        SDEngine::ExposureReport exposure_report;
        if (options.report_exposure_path)
        {
            request.exposure_report = &exposure_report;
        }
        if (options.pix_capture)
        {
            if (!pix_capture.IsAvailable())
            {
                // PIX が無い環境は FAIL でなく理由付きの SKIP にする。
                SDEngine::LogWarning("PIX の WinPixGpuCapturer.dll を使えないので、PIX のキャプチャは SKIP する");
                return SDEngine::ExitCode::MISSING_DATA;
            }
            const std::filesystem::path capture_file =
                SDEngine::RenderHardwareInterface::PixCapture::MakeCaptureFileName(GetCapturesDirectory(options));
            if (frame_count < 2)
            {
                SDEngine::LogError("--pix-capture には --frames を 2 以上にする");
                return SDEngine::ExitCode::BAD_ARGUMENTS;
            }
            static_cast<void>(pix_capture.RequestCapture(capture_file));
            request.pix_capture = &pix_capture;
            // 1 フレーム目は描画先が未初期化で、PIX がキャプチャの始めに描画先をコピーすると Debug Layer が
            // エラー（ID 1422）を出す。メッセージは抑制せず、描画先が初期化された 2 フレーム目を撮る。
            request.pix_capture_frame = 1;
        }
        request.barrier_mode = options.barrier_mode;
        if (options.compare_variants)
        {
            // 2 つの設定で順に描いて画像を比べる。frame_ms は --pass-timings があるときだけ測る。
            return SDEngine::RunVariantComparison(**device, options, *scene, request);
        }
        const auto image = (*scene)(**device, request);
        if (!image)
        {
            // 描くのに要るデータ（Sponza など）が無いときは、FAIL でなく理由付きの SKIP にする。
            if (image.error() == SDEngine::TEST_SCENE_DATA_MISSING)
            {
                SDEngine::LogWarning("描くのに要るデータが無いので、このテストシーンは SKIP する");
                return SDEngine::ExitCode::MISSING_DATA;
            }
            return SDEngine::ExitCode::FAIL;
        }
        if (const auto waited = (*device)->WaitForIdle(); !waited)
        {
            SDEngine::LogError(std::format("終わりの GPU の待ちに失敗した: {}", DescribeHresult(waited.error())));
            return SDEngine::ExitCode::FAIL;
        }
        const uint32_t errors = (*device)->GetDebugErrorCount();
        const uint32_t warnings = (*device)->GetDebugWarningCount();
        SDEngine::LogInfo(std::format("描いたフレーム: {}", frame_count));
        SDEngine::LogInfo(std::format("Debug Layer: エラー {}、警告 {}", errors, warnings));
        if (options.frame_stats_path)
        {
            if (const auto written = SDEngine::WriteDemoRunCsv(demo_run_stats, *options.frame_stats_path); !written)
            {
                SDEngine::LogError(written.error());
                return SDEngine::ExitCode::FAIL;
            }
            const auto tolerance = ReadDemoFlickerTolerance();
            if (!tolerance)
            {
                SDEngine::LogError(std::format("通し再生: FAIL（{}）", tolerance.error()));
                return SDEngine::ExitCode::FAIL;
            }
            const SDEngine::DemoRunVerdict verdict = SDEngine::JudgeDemoRun(demo_run_stats, *tolerance);
            SDEngine::LogInfo(std::format("通し再生: {}（隣のフレームの平均輝度の差の最大 {:.4f}）{}",
                                          verdict.passed ? "PASS" : "FAIL", verdict.max_luminance_delta,
                                          verdict.reason));
            if (!verdict.passed)
            {
                // CSV は書いたので、どのフレームで落ちたかはそこから読める。
                return SDEngine::ExitCode::FAIL;
            }
        }

        if (options.pix_capture)
        {
            const auto captured = pix_capture.TakeResult();
            if (!captured || !captured->ok)
            {
                SDEngine::LogError(std::format("PIX のキャプチャに失敗した: {}",
                                               captured ? captured->error : std::string("キャプチャが始まらなかった")));
                return SDEngine::ExitCode::FAIL;
            }
            SDEngine::LogInfo(std::format("PIX のキャプチャを書いた: {}", captured->path.string()));
        }

        if (options.report_exposure_path)
        {
            // 最後のフレームの自動露出の報告を JSON に書く。
            if (!exposure_report.is_valid)
            {
                SDEngine::LogError("--report-exposure: このシーンから自動露出の状態を読み戻せない");
                return SDEngine::ExitCode::FAIL;
            }
            const nlohmann::json json = {{"ev", exposure_report.ev},
                                         {"histogram", exposure_report.histogram},
                                         {"ev_min", exposure_report.histogram_ev_min},
                                         {"ev_max", exposure_report.histogram_ev_max},
                                         {"settings",
                                          {{"mode", exposure_report.mode},
                                           {"limit_min", exposure_report.limit_min},
                                           {"limit_max", exposure_report.limit_max},
                                           {"low_percent", exposure_report.low_percent},
                                           {"high_percent", exposure_report.high_percent},
                                           {"compensation", exposure_report.compensation}}}};
            std::ofstream file(*options.report_exposure_path, std::ios::binary | std::ios::trunc);
            file << json.dump(2);
            if (!file)
            {
                SDEngine::LogError(
                    std::format("--report-exposure の JSON を書けない: {}", options.report_exposure_path->string()));
                return SDEngine::ExitCode::FAIL;
            }
        }
        if (options.pass_timings_path)
        {
            const auto judged = WritePassTimings(*options.pass_timings_path, pass_timings,
                                                 std::string((*device)->GetAdapterName()), request, errors + warnings);
            if (!judged)
            {
                return SDEngine::ExitCode::FAIL;
            }
            if (*judged == SDEngine::RenderGraph::JudgeKind::Fail || errors + warnings != 0)
            {
                return SDEngine::ExitCode::FAIL;
            }
            return SDEngine::ExitCode::PASS;
        }
        if (options.compare_path)
        {
            return SDEngine::CompareWithCandidate(*image, *options.compare_path, (*device)->GetAdapterName(),
                                                  (*device)->GetDriverVersion(), errors + warnings);
        }
        if (options.capture_path)
        {
            const auto saved =
                SDEngine::Asset::SaveImagePng(*options.capture_path, image->pixels, image->width, image->height);
            if (!saved)
            {
                SDEngine::LogError(std::format("PNG を書けない: {}: {}", options.capture_path->string(),
                                               DescribeHresult(saved.error())));
                return SDEngine::ExitCode::FAIL;
            }
            SDEngine::LogInfo(std::format("キャプチャを書いた: {}", options.capture_path->string()));
        }
        return errors + warnings == 0 ? SDEngine::ExitCode::PASS : SDEngine::ExitCode::FAIL;
    }
} // namespace SDEngine::App

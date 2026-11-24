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
#include "Scene/Animation/AnimationProvider.h"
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
#include "Runtime/AnimationLibrary.h"
#include "Runtime/CommandLine.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ImageComparison.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/TestScenes.h"
#include "Runtime/VariantComparison.h"

namespace
{
    constexpr uint32_t WINDOW_WIDTH = 1280;
    constexpr uint32_t WINDOW_HEIGHT = 720;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    // ECS のシーンを描くときの背景。ヘッドレスのテストシーン（TestScenes.cpp の DEFAULT_CLEAR_COLOR）と同じにする
    // （接続して描いた絵と、単体で描いた絵を比べる。FR-EDT-09）。
    constexpr std::array<float, 4> SCENE_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
    constexpr std::array<float, 24> VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};
    // D3D12_RESOURCE_STATE_PRESENT。Runtime.exe では d3d12.h を読まないため（cpp-runtime.md）。
    constexpr uint32_t RESOURCE_STATE_PRESENT = 0;

    // 今のフレームの描画の構成（クリア → シーン。バックバッファへ描く）を、Render Graph に宣言して Compile する。
    // 描画の実行はまだ Render Graph を通していない（RenderPipeline の要件で置き換える）ので、execute は空。
    // Render Graph Viewer（FR-DBG-04）へグラフの情報を送る元にする（FR-RG-06）。
    // with_picking のときは、クリック選択（FR-SV-04）の ID バッファの描画と読み戻しを、Editor Overlay の前に足す
    // （ID テクスチャへの書き込み → 読み戻しの読み取り。FR-RG-01、D-RND-10）。
    void DeclareFrameStructure(SDEngine::RenderGraph::RenderGraph& graph,
                               const SDEngine::RenderHardwareInterface::Texture& back_buffer, bool with_picking)
    {
        namespace Rg = SDEngine::RenderGraph;
        graph.Reset();
        const Rg::TextureHandle output = graph.ImportTexture(
            "BackBuffer",
            {.width = back_buffer.GetWidth(), .height = back_buffer.GetHeight(), .format = back_buffer.GetFormat()});
        graph.AddPass(
            "Clear", [output](Rg::RenderGraphBuilder& builder) { builder.Write(output); },
            [](Rg::RenderGraphContext&) {});
        graph.AddPass(
            "Scene", [output](Rg::RenderGraphBuilder& builder) { builder.Write(output); },
            [](Rg::RenderGraphContext&) {});
        if (with_picking)
        {
            const Rg::TextureHandle ids =
                graph.ImportTexture("IdBuffer", {.width = back_buffer.GetWidth(),
                                                 .height = back_buffer.GetHeight(),
                                                 .format = SDEngine::RenderHardwareInterface::Format::R32Uint});
            const Rg::TextureHandle pick_result = graph.ImportTexture(
                "PickResult", {.width = 1, .height = 1, .format = SDEngine::RenderHardwareInterface::Format::R32Uint});
            graph.AddPass(
                "IdBuffer", [ids](Rg::RenderGraphBuilder& builder) { builder.Write(ids); },
                [](Rg::RenderGraphContext&) {});
            graph.AddPass(
                "PickReadback",
                [ids, pick_result](Rg::RenderGraphBuilder& builder) {
                    builder.Read(ids);
                    builder.Write(pick_result);
                },
                [](Rg::RenderGraphContext&) {});
            graph.AddPass(
                "EditorOverlay", [output](Rg::RenderGraphBuilder& builder) { builder.Write(output); },
                [](Rg::RenderGraphContext&) {});
        }
        graph.Compile();
    }

    std::string DescribeHresult(HRESULT hr)
    {
        return std::format("0x{:08X}", static_cast<uint32_t>(hr));
    }

    // スワップチェーンの大きさが変わったら、深度も同じ大きさで作り直す。まだ作っていなければ何もしない。
    // GPU が使い終えてから放す。
    SDEngine::Result<void> EnsureDepthSize(SDEngine::RenderHardwareInterface::Device& device,
                                           SDEngine::RenderHardwareInterface::FrameResources& frames,
                                           std::unique_ptr<SDEngine::RenderHardwareInterface::Texture>& depth,
                                           const SDEngine::RenderHardwareInterface::Texture& back_buffer)
    {
        if (!depth || (depth->GetWidth() == back_buffer.GetWidth() && depth->GetHeight() == back_buffer.GetHeight()))
        {
            return {};
        }
        if (const auto idle = frames.WaitIdle(); !idle)
        {
            return std::unexpected(idle.error());
        }
        auto created = SDEngine::RenderHardwareInterface::Texture::CreateDepthStencil(device, back_buffer.GetWidth(),
                                                                                      back_buffer.GetHeight());
        if (!created)
        {
            return std::unexpected(created.error());
        }
        depth = std::move(*created);
        return {};
    }

    // 終わるときに、確保中の GPU メモリとプライベートバイト数をログに残す（FR-RHI-03）。
    void LogMemoryUsage(SDEngine::RenderHardwareInterface::Device& device)
    {
        const auto statistics = device.GetMemoryAllocator().GetStatistics();
        SDEngine::LogInfo(std::format("D3D12MA: 確保 {} バイト、{} 個。プライベートバイト数: {}",
                                      statistics.allocation_bytes, statistics.allocation_count,
                                      SDEngine::GetPrivateBytes()));
    }

    // 元のフォルダ Runtime/Shaders/ があればそれを、無ければ exe の隣の Shaders/ を読む（D-ENG-57）。
    // 元のフォルダを読むので、ビルドし直さなくても書き換えたシェーダが反映される。
    SDEngine::Result<std::filesystem::path> ResolveShaderDirectory(const SDEngine::CommandLineOptions& options)
    {
        if (options.shader_dir)
        {
            return *options.shader_dir;
        }
#ifdef SDENGINE_SHADER_SOURCE_DIR
        const std::filesystem::path source_directory(SDENGINE_SHADER_SOURCE_DIR);
        std::error_code error;
        if (std::filesystem::is_directory(source_directory, error))
        {
            return source_directory;
        }
#endif
        return SDEngine::RenderHardwareInterface::GetShaderDirectory();
    }

    // バイト列をそのまま書く。テキストモードだと改行が CRLF になり、リポジトリのファイルと比べられない。
    bool WriteBinaryFile(const std::filesystem::path& path, const std::string& content)
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.write(content.data(), static_cast<std::streamsize>(content.size()));
        stream.flush();
        if (!stream)
        {
            SDEngine::LogError(std::format("ファイルを書けない: {}", path.string()));
            return false;
        }
        return true;
    }

    int32_t EmitProtocol(const std::filesystem::path& directory)
    {
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error)
        {
            SDEngine::LogError(std::format("フォルダを作れない: {}（{}）", directory.string(), error.message()));
            return 1;
        }
        if (!WriteBinaryFile(directory / "protocol.json", SDEngine::EditorLink::WriteProtocolJson()) ||
            !WriteBinaryFile(directory / "schema.json", SDEngine::EditorLink::WriteEditorSchemaJson()))
        {
            return 1;
        }
        return 0;
    }

    // ECS のシーンを窓に描くための一式（FR-ECS-04）。RenderExtractSystem が作る RenderScene を、DeferredRenderer
    // （FR-RND-01）が描く。 device、heap、frames より先に壊す（Run の中で、それらより後に宣言する）。
    struct SceneView
    {
        SceneView(SDEngine::RenderHardwareInterface::Device& device,
                  SDEngine::RenderHardwareInterface::DescriptorHeap& heap,
                  SDEngine::RenderHardwareInterface::FrameResources& frames,
                  const SDEngine::Asset::AssetRegistry& registry, std::filesystem::path project_root)
            : textures(device, heap, frames), uploader(device, heap, frames, textures), library(registry, project_root),
              animation(registry, std::move(project_root))
        {
        }

        SDEngine::RenderPipeline::TextureUploader textures;
        SDEngine::RenderPipeline::ModelUploader uploader;
        SDEngine::ModelLibrary library;
        SDEngine::AnimationLibrary animation;
        // Deferred 描画（FR-RND-01）。シーンの描画はこれ。材質の表は textures より先に壊す（宣言の逆順）。
        std::unique_ptr<SDEngine::RenderPipeline::MaterialCache> materials;
        std::unique_ptr<SDEngine::RenderPipeline::DeferredRenderer> deferred;
        std::unique_ptr<SDEngine::RenderGraph::TransientResourcePool> graph_pool;
        SDEngine::RenderGraph::RenderGraph graph;
        SDEngine::RenderHardwareInterface::GpuMarkers graph_markers;
        // 選択マスク（アウトライン）と ID バッファ（クリック選択）は、まだ EditorMeshRenderer が描く。
        std::unique_ptr<SDEngine::RenderPipeline::EditorMeshRenderer> renderer;
        std::unique_ptr<SDEngine::RenderHardwareInterface::Texture> depth;
        // エディタのビューに足す表示（FR-SV-02）。エディタにつないでいるときだけ作る。作れなかったら、overlay_failed
        // を立てて 二度と作らない。textures、uploader より先に壊す。
        std::unique_ptr<SDEngine::RenderPipeline::EditorOverlay> overlay;
        bool overlay_failed = false;
        // クリック選択（FR-SV-04）の ID バッファと読み戻し。最初の頼みで作る。作れなかったら、pick_failed を立てて
        // 二度と作らない。textures、uploader より先に壊す（宣言の逆順）。
        std::unique_ptr<SDEngine::RenderPipeline::IdBufferPass> id_pass;
        std::unique_ptr<SDEngine::RenderPipeline::PickReadback> pick_readback;
        bool pick_failed = false;
        // 深度の読み戻し（PickAt の depth。FR-PLC-02）を頼んだときのカメラ。結果が戻るまで（1
        // フレーム遅れてよい）持つ。
        struct DepthPickEntry
        {
            uint64_t id = 0;
            SDEngine::EditorLink::DepthPickContext context;
        };
        std::vector<DepthPickEntry> depth_picks;
    };

    // クリック選択（FR-SV-04）の GPU の仕事。GPU が終えた読み戻しを受け取って Picking に返す（PollPicking。シーンを描く
    // かどうかによらず毎フレーム）。頼みがあれば、ID バッファを描いて 1 画素ずつ読み戻す（RenderPicking。シーンを描いた
    // あと、Editor Overlay より前）。ID バッファは、頼みがあるフレームだけ描く。
    void PollPicking(SDEngine::EditorLink::Picking& picking, SceneView& view)
    {
        if (!view.pick_readback)
        {
            return;
        }
        while (const auto result = view.pick_readback->Poll())
        {
            if (!result->is_depth)
            {
                if (result->succeeded)
                {
                    picking.Complete(result->tag, result->value, result->scene_id);
                }
                else
                {
                    // 読み戻せなかった。背景（0）として扱わず、捨てる（選択を変えない）。
                    picking.Cancel(result->tag);
                }
                continue;
            }
            const auto entry = std::ranges::find(view.depth_picks, result->tag, &SceneView::DepthPickEntry::id);
            if (entry == view.depth_picks.end() || !result->succeeded)
            {
                // 深度が読めなかった、または頼みの記録が無い。捨てる。
                if (entry != view.depth_picks.end())
                {
                    view.depth_picks.erase(entry);
                }
                picking.Cancel(result->tag);
                continue;
            }
            const SDEngine::EditorLink::DepthPickContext context = entry->context;
            view.depth_picks.erase(entry);
            picking.CompleteDepth(result->tag, result->depth, context);
        }
    }

    void CancelPendingPicks(SDEngine::EditorLink::Picking& picking)
    {
        while (const auto request = picking.TakePending())
        {
            picking.Cancel(request->id);
        }
    }

    void RenderPicking(SDEngine::EditorLink::Picking& picking, SceneView& view,
                       SDEngine::RenderHardwareInterface::Device& device,
                       SDEngine::RenderHardwareInterface::DescriptorHeap& heap,
                       SDEngine::RenderHardwareInterface::FrameResources& frames,
                       const SDEngine::RenderPipeline::RenderScene& scene, uint64_t scene_id,
                       const SDEngine::RenderHardwareInterface::Texture& back_buffer, float pivot_distance,
                       bool draw_icons)
    {
        if (!picking.HasPending())
        {
            return;
        }
        if (view.pick_failed || !view.renderer)
        {
            CancelPendingPicks(picking);
            return;
        }
        if (!view.id_pass)
        {
            auto pass = SDEngine::RenderPipeline::IdBufferPass::Create(device, heap, frames);
            if (!pass)
            {
                view.pick_failed = true;
                SDEngine::LogError(
                    std::format("クリック選択の ID バッファを作れない（選べない）: {}", DescribeHresult(pass.error())));
                CancelPendingPicks(picking);
                return;
            }
            view.id_pass = std::move(*pass);
            view.pick_readback = std::make_unique<SDEngine::RenderPipeline::PickReadback>(device, frames);
        }
        if (!view.id_pass->Render(scene, view.library.GetGpuModels(), *view.renderer, back_buffer.GetWidth(),
                                  back_buffer.GetHeight(), draw_icons))
        {
            CancelPendingPicks(picking);
            return;
        }
        while (const auto request = picking.TakePending())
        {
            const bool inside = request->x >= 0 && request->y >= 0;
            if (request->kind == SDEngine::EditorLink::PickRequestKind::Depth)
            {
                // 深度の読み戻し。カメラが無い（描いていない）ときは、何も写らないので、当たらなかったとして答える。
                if (!inside || !scene.camera ||
                    !view.pick_readback->RequestDepth(*view.id_pass->GetDepthTexture(),
                                                      static_cast<uint32_t>(request->x),
                                                      static_cast<uint32_t>(request->y), request->id))
                {
                    picking.Cancel(request->id);
                    continue;
                }
                const SDEngine::RenderPipeline::Camera& camera = scene.camera->camera;
                view.depth_picks.push_back({.id = request->id,
                                            .context = {.eye = camera.position,
                                                        .rotation = camera.rotation,
                                                        .fov_y = camera.fov_y,
                                                        .near_plane = camera.near_plane,
                                                        .far_plane = camera.far_plane,
                                                        .width = back_buffer.GetWidth(),
                                                        .height = back_buffer.GetHeight(),
                                                        .pivot_distance = pivot_distance}});
                continue;
            }
            if (!inside || !view.pick_readback->Request(*view.id_pass->GetTexture(), static_cast<uint32_t>(request->x),
                                                        static_cast<uint32_t>(request->y), request->id, scene_id))
            {
                picking.Cancel(request->id);
            }
        }
    }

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

    // --pass-timings の JSON を書く（FR-DBG-03）。パスごとの平均、合計、フレームの差、比、アダプタ名、判定。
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

    std::optional<std::filesystem::path> FindProjectDirectory(const SDEngine::CommandLineOptions& options);

    // PIX のキャプチャ（.wpix）の書き先（D-ENG-52）。プロジェクトの根の Build/Captures/。根が無ければ exe の隣の
    // Captures/。
    std::filesystem::path GetCapturesDirectory(const SDEngine::CommandLineOptions& options)
    {
        if (const auto project_directory = FindProjectDirectory(options))
        {
            return *project_directory / "Build" / "Captures";
        }
        std::wstring buffer(MAX_PATH, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        buffer.resize(length);
        return std::filesystem::path(buffer).parent_path() / "Captures";
    }

    // 窓もスワップチェーンも作らず、テストシーンを描画先のテクスチャに描く（D-TST-08）。無人でも止まらない。
    int32_t RunHeadless(const SDEngine::CommandLineOptions& options)
    {
        const auto scene = SDEngine::FindTestScene(*options.scene);
        if (!scene)
        {
            SDEngine::LogError(std::format("知らないテストシーン: {}", *options.scene));
            return SDEngine::ExitCode::BAD_ARGUMENTS;
        }

        // PIX の DLL は、D3D12 のデバイスを作る前に読み込む（FR-DBG-08）。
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
        if (options.resolution)
        {
            request.width = options.resolution->width;
            request.height = options.resolution->height;
        }
        if (options.pass_timings_path)
        {
            // 最初の 120 フレームを捨て、続く 60 フレームを平均する（FR-DBG-03）。
            if (frame_count <= pass_timings.discard_frames)
            {
                SDEngine::LogError(
                    std::format("--pass-timings には --frames を {} より大きくする", pass_timings.discard_frames));
                return SDEngine::ExitCode::BAD_ARGUMENTS;
            }
            request.pass_timings = &pass_timings;
        }
        if (options.pix_capture)
        {
            if (!pix_capture.IsAvailable())
            {
                // PIX が無い環境は FAIL でなく理由付きの SKIP にする（U-03-3）。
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
            // 2 つの設定で順に描いて画像を比べる（FR-RG-07）。frame_ms は --pass-timings があるときだけ測る。
            return SDEngine::RunVariantComparison(**device, options, *scene, request);
        }
        const auto image = (*scene)(**device, request);
        if (!image)
        {
            // 描くのに要るデータ（Sponza など）が無いときは、FAIL でなく理由付きの SKIP にする（D-ENG-57）。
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

    // CaptureFrame の依頼の絵（コピーを記録したフレームは、GPU が終えるまで待ってから読む）を、PNG に書いて答える。
    void WriteCapturedFrame(SDEngine::RenderHardwareInterface::FrameResources& frames,
                            const SDEngine::RenderHardwareInterface::ReadbackBuffer& readback,
                            SDEngine::EditorLink::FrameCaptureService& service)
    {
        const std::filesystem::path path = std::filesystem::path(std::u8string(
            reinterpret_cast<const char8_t*>(service.GetPending().path.data()), service.GetPending().path.size()));
        if (const auto idle = frames.WaitIdle(); !idle)
        {
            service.Fail(std::format("GPU の完了を待てない: {}", DescribeHresult(idle.error())));
            return;
        }
        const auto pixels = readback.Read();
        if (!pixels)
        {
            service.Fail(std::format("描いた画像を読み戻せない: {}", DescribeHresult(pixels.error())));
            return;
        }
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        const auto saved = SDEngine::Asset::SaveImagePng(path, *pixels, readback.GetWidth(), readback.GetHeight());
        if (!saved)
        {
            service.Fail(std::format("PNG を書けない: {}", DescribeHresult(saved.error())));
            return;
        }
        SDEngine::LogInfo(std::format("[EditorLink] CaptureFrame: {} に {}x{} を書いた", path.string(),
                                      readback.GetWidth(), readback.GetHeight()));
        service.Complete(readback.GetWidth(), readback.GetHeight());
    }

    // F（FocusSelection）の対象の箱。選択（SetSelection）したエンティティの箱（FR-SV-03）。モデルが無いとき（ランタイムが
    // プロジェクトのフォルダを知らない）は、メッシュのエンティティも 1 m の立方体で扱う。
    std::optional<SDEngine::Bounds> FindMeshLocalBounds(SDEngine::ModelLibrary* models,
                                                        const SDEngine::AssetRef& reference)
    {
        if (models == nullptr)
        {
            return std::nullopt;
        }
        const auto mesh = models->FindMesh(reference);
        if (!mesh)
        {
            return std::nullopt;
        }
        const SDEngine::Asset::ModelData& model = models->GetModel(mesh->model);
        if (mesh->mesh >= model.meshes.size())
        {
            return std::nullopt;
        }
        return SDEngine::EditorLink::ComputeMeshLocalBounds(model.meshes[mesh->mesh]);
    }

    SDEngine::Bounds ComputeEditorSelectionBounds(SDEngine::Scene::SceneHolder& scene_holder,
                                                  SDEngine::ModelLibrary* models)
    {
        const SDEngine::EditorLink::MeshBoundsFunction mesh_bounds = [models](const SDEngine::AssetRef& reference) {
            return FindMeshLocalBounds(models, reference);
        };
        return SDEngine::EditorLink::ComputeSelectionBounds(scene_holder.Get(),
                                                            SDEngine::GetRenderExtractContext().selection, mesh_bounds);
    }

    // Scene View のカメラ（FR-SV-03）から、描画の Camera を作る。
    SDEngine::RenderPipeline::Camera MakeSceneViewCamera(const SDEngine::EditorLink::SceneCameraController& controller)
    {
        SDEngine::RenderPipeline::Camera camera;
        camera.position = controller.GetPosition();
        camera.rotation = controller.GetRotation();
        return camera;
    }

    // エディタへ初期化の段階を知らせる。送れなくても、初期化は続ける（切断は、ループの中で扱う）。
    void ReportProgress(SDEngine::EditorLink::EditorSession* editor, std::string_view stage, int32_t percent)
    {
        if (editor != nullptr)
        {
            static_cast<void>(editor->SendInitProgress({.stage = std::string(stage), .percent = percent}));
        }
    }

    // メッセージを受けるたびに呼ぶ。終了の判定（Shutdown）は EditorLifetime が行う。
    void NoteEditorMessage(const SDEngine::EditorLink::Envelope& envelope,
                           SDEngine::EditorLink::EditorLifetime& editor_lifetime)
    {
        editor_lifetime.NoteMessage(envelope);
        SDEngine::LogInfo(std::format("エディタから受信: {}", envelope.type));
        // 選択（SetSelection）は、選択アウトラインの対象として、描画データの取り出しに渡す（FR-SV-02）。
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
    int32_t RunNullRender(const SDEngine::CommandLineOptions& options, SDEngine::EditorLink::EditorSession& editor,
                          SDEngine::EditorLink::EditorLifetime& editor_lifetime,
                          SDEngine::Scene::SystemRunner& system_runner, SDEngine::Scene::SceneHolder& scene_holder,
                          SDEngine::EditorLink::SyncReceiver& sync_receiver,
                          std::optional<SDEngine::EditorLink::FaultInjector>& fault_injector,
                          SDEngine::Scene::PlayController& play_controller,
                          const SDEngine::Asset::AssetRegistry& asset_registry,
                          const std::optional<std::filesystem::path>& project_directory)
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
        // GPU を使わないので、PIX のキャプチャは使えない（FR-DBG-08）。
        static_cast<void>(
            editor.Send(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::PixStatus{.available = false})));
        // ハングの検知の心拍（FR-EDT-15）。メインループの frameIndex を載せる。
        editor.StartHeartbeat();
        SDEngine::LogInfo("--null-render: GPU を使わずに待つ");

        using Clock = std::chrono::steady_clock;
        SDEngine::EditorLink::StatsSender stats_sender(
            [&editor](std::string_view json) { static_cast<void>(editor.SendJson(json)); });
        // Rendering Debugger（FR-DBG-01）。自己登録されたパネルを持ち、エディタとのやり取りを受け持つ。
        SDEngine::DebugPanels debug_panels;
        SDEngine::EditorLink::DebugPanelService debug_service(
            debug_panels,
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); });
        // Scene View のカメラ（FR-SV-03）。GPU もウィンドウも要らないので、ここでも同じように動く（統合テスト）。
        // F の対象の箱を求めるため、メッシュの境界は、GPU に載せない ModelLibrary から引く。
        std::optional<SDEngine::ModelLibrary> models;
        models.emplace(asset_registry, project_directory.value_or(std::filesystem::path()));
        SDEngine::EditorLink::ViewCameraService camera_service(
            {.test_mode = options.test_mode},
            [&editor](const SDEngine::EditorLink::Envelope& envelope) { static_cast<void>(editor.Send(envelope)); },
            [&] { return ComputeEditorSelectionBounds(scene_holder, models ? &*models : nullptr); });
        SDEngine::TaskScheduler& scheduler = SDEngine::TaskScheduler::GetCurrent();
        uint32_t frame = 0;
        Clock::time_point previous_frame = Clock::now();
        while (options.frame_count == 0 || frame < options.frame_count)
        {
            editor.SetHeartbeatFrameIndex(static_cast<int32_t>(frame));
            editor.ProcessCommands(sync_receiver, static_cast<int32_t>(frame),
                                   [&](const SDEngine::EditorLink::Envelope& envelope) {
                                       NoteEditorMessage(envelope, editor_lifetime);
                                       debug_service.HandleMessage(envelope);
                                       camera_service.HandleMessage(envelope);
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
            // ためたログを送る（受信の処理のあと。10 Hz まで。FR-EDT-12）。
            editor.PumpLogs(Clock::now());
            debug_service.Update(Clock::now());
            const Clock::time_point now = Clock::now();
            camera_service.Update(std::chrono::duration<float>(now - previous_frame).count(), now);
            previous_frame = now;
            scheduler.BeginFrame();
            system_runner.Run(scene_holder.Get(), play_controller.BeginFrame());
            stats_sender.Update(Clock::now(), SDEngine::EditorLink::StatsSample{});
            ++frame;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return 0;
    }

    void LogExecutionOrder(const SDEngine::Scene::SystemRunner& runner)
    {
        constexpr std::array<std::string_view, SDEngine::FRAME_TIMING_COUNT> STAGE_NAMES = {
            "Initialization", "Simulation", "Presentation"};
        const auto order = runner.GetExecutionOrder();
        for (const auto& [stage, names] : std::views::enumerate(order))
        {
            std::string joined;
            for (const std::string& name : names)
            {
                joined += joined.empty() ? name : " -> " + name;
            }
            SDEngine::LogInfo(std::format("システムの順番 {}: {}", STAGE_NAMES[static_cast<uint32_t>(stage)],
                                          joined.empty() ? "(なし)" : joined));
        }
    }

    // プロジェクトの根: --project-dir、無ければ exe の場所から上へたどって SDEngine.slnx
    // のあるフォルダ。見つからなければ空。
    std::optional<std::filesystem::path> FindProjectDirectory(const SDEngine::CommandLineOptions& options)
    {
        if (options.project_dir)
        {
            return options.project_dir;
        }
        std::wstring buffer(MAX_PATH, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        buffer.resize(length);
        std::error_code error;
        for (std::filesystem::path directory = std::filesystem::path(buffer).parent_path(); !directory.empty();
             directory = directory.parent_path())
        {
            if (std::filesystem::exists(directory / "SDEngine.slnx", error))
            {
                return directory;
            }
            if (directory == directory.root_path())
            {
                break;
            }
        }
        return std::nullopt;
    }

    int32_t Run(const SDEngine::CommandLineOptions& options)
    {
        if (!options.emit_protocol_directory.empty())
        {
            return EmitProtocol(options.emit_protocol_directory);
        }
        if (options.scene)
        {
            return RunHeadless(options);
        }

        // システムの順番は起動時に決める。循環や指定先の誤りは、ここで止める（D-ENV-09、20_ECS §3.2）。
        const auto schedule = SDEngine::Scene::BuildSchedule(SDEngine::Scene::SystemRegistry::Get().GetSystems());
        if (!schedule)
        {
            SDEngine::LogError(std::format("システムの順番を決められない: {}", schedule.error().message));
            return 1;
        }
        SDEngine::Scene::SystemRunner system_runner(*schedule);
        LogExecutionOrder(system_runner);
        // GUID からパスを引く表（FR-PRJ-05）。起動時に Assets/ の .meta をすべて読んで作る。Scan の警告（.meta が無い、
        // GUID が重なる）はログに出る。Volume の Profile と Profile の Texture は、この表で引く（Profile
        // の読み込みの配線は FR-VOL-02 とシーンの同期が足す。VolumeInputBuilder の MakeGuidProfileResolver で引ける）。
        SDEngine::Asset::AssetRegistry asset_registry;
        const auto project_directory = FindProjectDirectory(options);
        if (project_directory)
        {
            std::vector<std::string> asset_folders = {"Assets"};
            for (const std::filesystem::path& root : options.asset_roots)
            {
                // 絶対パスは、プロジェクトの下のものだけ、相対にして足す（表のパスはプロジェクトからの相対）。
                const std::filesystem::path relative =
                    root.is_absolute() ? root.lexically_relative(*project_directory) : root;
                if (relative.empty() || *relative.begin() == "..")
                {
                    SDEngine::LogWarning(
                        std::format("--asset-root がプロジェクトの外（無視する）: {}", root.generic_string()));
                    continue;
                }
                asset_folders.push_back(relative.generic_string());
            }
            asset_registry.Scan(*project_directory, asset_folders);
            SDEngine::LogInfo(
                std::format("GUID の表: {} 件（{}）", asset_registry.GetCount(), project_directory->generic_string()));
        }
        // Render Pipeline Asset（FR-INS-09）。Assets/Settings/ の .renderpipeline の先頭の 1
        // つを読む。無い、または読めない ときは、既定値で動く。動きにつながっているのは Shadows と Default Volume
        // Profile だけ（ほかは保持）。
        SDEngine::RenderPipeline::RenderPipelineAsset render_pipeline_asset;
        std::optional<SDEngine::RenderPipeline::VolumeProfile> default_volume_profile;
        if (project_directory)
        {
            const auto asset_file =
                SDEngine::Asset::SelectRenderPipelineAssetFile(*project_directory / "Assets" / "Settings");
            if (!asset_file)
            {
                SDEngine::LogInfo("Render Pipeline Asset が無い。既定値で動く");
            }
            else if (auto loaded = SDEngine::Asset::LoadRenderPipelineAssetFile(*asset_file); !loaded)
            {
                SDEngine::LogWarning(std::format("Render Pipeline Asset を読めない（既定値で動く）: {} {}",
                                                 asset_file->generic_string(), loaded.error().message));
            }
            else
            {
                render_pipeline_asset.SetDesc(std::move(*loaded));
                SDEngine::LogInfo(std::format("Render Pipeline Asset: {}", asset_file->generic_string()));
            }
        }
        // Default Volume Profile を、アセットの参照から読み直す（起動時と、DocPatch / DocSet で変わったとき）。
        // 無参照、表に無い、読めないときは、Default Profile 無しにする。
        const auto reload_default_volume_profile = [&]() {
            default_volume_profile.reset();
            if (project_directory)
            {
                default_volume_profile = SDEngine::RenderPipeline::LoadDefaultVolumeProfile(
                    render_pipeline_asset, asset_registry, *project_directory);
            }
        };
        reload_default_volume_profile();
        uint64_t applied_pipeline_revision = render_pipeline_asset.GetRevision();
        // 全体送り直し（FR-EDT-14）が Scene を持ち替えるので、Scene は SceneHolder が持つ。毎フレーム Get()
        // で引き直し、 Scene& をフレームをまたいで持たない。
        SDEngine::Scene::SceneHolder scene_holder(std::make_unique<SDEngine::Scene::Scene>());
        SDEngine::EditorLink::SyncReceiver sync_receiver(scene_holder);
        std::optional<SDEngine::EditorLink::FaultInjector> fault_injector;
        if (options.fault_corrupt)
        {
            fault_injector = SDEngine::EditorLink::FaultInjector::ParseCorrupt(*options.fault_corrupt);
        }
        // エディタにつながない実行（単体の Runtime.exe）は、常に再生中として回す。
        SDEngine::Scene::PlayController play_controller;
        play_controller.SetState(SDEngine::Scene::PlayState::Playing);

        // エディタにつなぐのは D3D12 の初期化より前（初期化が長くても、エディタは接続だけは確かめられるように）。
        // つなげなければ、--connect-retry の秒数のあいだ再試行する。つないだら、すぐ Hello を送る（FR-EDT-13）。
        std::unique_ptr<SDEngine::EditorLink::EditorSession> editor;
        SDEngine::EditorLink::EditorLifetime editor_lifetime(options.editor_pid, !options.no_exit_on_disconnect);
        if (options.editor_endpoint)
        {
            auto connected = SDEngine::EditorLink::EditorSession::ConnectWithRetry(
                *options.editor_endpoint, std::chrono::seconds(options.connect_retry_seconds));
            if (!connected)
            {
                SDEngine::LogError(std::format("エディタにつなげない: {}", DescribeHresult(connected.error())));
                return 1;
            }
            editor = std::move(*connected);
            editor->SetExitOnReject(!options.no_exit_on_disconnect);
            // エディタにつないだときの再生の状態の主はエディタ（notes C §3）。つなぐまでは止めておき、SetPlayState
            // で変える。
            play_controller.SetState(SDEngine::Scene::PlayState::Stopped);
            editor->SetPlayController(&play_controller);
            editor->SetGameClock(&system_runner.GetGameClock());
            SDEngine::LogInfo(
                std::format("エディタにつないだ: {}:{}", options.editor_endpoint->host, options.editor_endpoint->port));
            if (!editor->SendHello(SDEngine::EditorLink::BuildHello(options.session, GetCurrentProcessId())))
            {
                SDEngine::LogError("Hello を送れない");
                return 1;
            }
            if (options.null_render)
            {
                return RunNullRender(options, *editor, editor_lifetime, system_runner, scene_holder, sync_receiver,
                                     fault_injector, play_controller, asset_registry, project_directory);
            }
            ReportProgress(editor.get(), "Window", 10);
        }

        // エディタに埋め込むときの最上位の窓は、見せない。描くのは、ViewAttach で作る子ウィンドウ（FR-SV-01）。
        // 子ウィンドウができるまでの描き先と、メッセージを処理するスレッドの持ち主として、窓そのものは持つ。
        const bool embedded = editor != nullptr && !options.no_embed;
        auto window = SDEngine::Window::Create("SDEngine", WINDOW_WIDTH, WINDOW_HEIGHT, !embedded);
        if (!window)
        {
            SDEngine::LogError(std::format("ウィンドウを作れない: {}", DescribeHresult(window.error())));
            return 1;
        }

        ReportProgress(editor.get(), "Device", 30);
        // PIX の DLL は、D3D12 のデバイスを作る前に読み込む（FR-DBG-08）。
        SDEngine::RenderHardwareInterface::PixCapture pix_capture;
        if (options.pix)
        {
            pix_capture.LoadCapturer();
        }
        // Debug の構成では常に、Release では --debug-layer のときだけ有効にする（D-ENG-51）。
        const bool enable_debug_layer = SDEngine::IS_DEBUG || options.debug_layer;
        auto device = SDEngine::RenderHardwareInterface::Device::Create(
            {.enable_debug_layer = enable_debug_layer, .enable_gpu_based_validation = options.gpu_validation});
        if (!device)
        {
            SDEngine::LogError(std::format("D3D12 のデバイスを作れない: {}", DescribeHresult(device.error())));
            return 1;
        }

        const auto sdk = SDEngine::RenderHardwareInterface::GetLoadedAgilitySdkVersion();
        if (!sdk)
        {
            SDEngine::LogError(std::format("Agility SDK の版を読めない: {}", DescribeHresult(sdk.error())));
            return 1;
        }
        SDEngine::LogInfo(std::format("Agility SDK: {}.{}.{}.{}（SDK バージョン {}）: {}", sdk->major, sdk->minor,
                                      sdk->build, sdk->revision, sdk->minor, sdk->path));
        SDEngine::LogInfo(std::format("Debug Layer: {}", enable_debug_layer ? "有効" : "無効"));

        auto swap_chain = SDEngine::RenderHardwareInterface::SwapChain::Create(
            **device, (*window)->GetHandle(), (*window)->GetWidth(), (*window)->GetHeight());
        if (!swap_chain)
        {
            SDEngine::LogError(std::format("スワップチェーンを作れない: {}", DescribeHresult(swap_chain.error())));
            return 1;
        }
        // device と swap_chain より後ろに置く（Detach が GPU の完了を待つため）。view_host は surface より先に壊す。
        // Scene View のカメラ（FR-SV-03）。子ウィンドウのスレッドが入力を積むので、view_surface と view_host
        // より先に宣言する （後に壊れる）。F の対象の箱は、シーンの道具（scene_view）ができてから置く。
        std::function<SDEngine::Bounds()> selection_bounds_source;
        // クリック選択（FR-SV-04）。左クリックと PickAt を、ID バッファの読み戻しの頼みにして、結果を Picked と
        // PickAtResult で送る。番号から GUID は Scene が引く。camera_service が入力を渡すので、それより先に宣言する。
        std::optional<SDEngine::EditorLink::Picking> picking;
        if (editor)
        {
            picking.emplace(
                [&editor](const SDEngine::EditorLink::Envelope& envelope) {
                    static_cast<void>(editor->Send(envelope));
                },
                [&scene_holder](uint64_t scene_id, uint32_t entity_index) -> std::optional<SDEngine::Guid> {
                    // 読み戻しのあいだにシーンが入れ替わったら、番号は別のシーンのものなので引かない。
                    if (scene_holder.Get().GetId() != scene_id)
                    {
                        return std::nullopt;
                    }
                    const auto entity = scene_holder.Get().FindEntityByPickId(entity_index);
                    return entity ? std::optional<SDEngine::Guid>(entity->GetGuid()) : std::nullopt;
                });
        }
        // モデルのノード構成の問い合わせ QueryNodeTree（FR-PLC-02）。GUID の表でパスにして、その場で読んで答える。
        std::optional<SDEngine::EditorLink::NodeTreeService> node_tree_service;
        if (editor && project_directory)
        {
            node_tree_service.emplace(
                [&editor](const SDEngine::EditorLink::Envelope& envelope) {
                    static_cast<void>(editor->Send(envelope));
                },
                asset_registry, *project_directory);
        }
        // ギズモ（FR-SV-05）。Center の箱に使うモデルの道具は、scene_view ができてから置く。
        SDEngine::ModelLibrary* gizmo_models = nullptr;
        std::optional<SDEngine::EditorLink::GizmoController> gizmo;
        if (editor)
        {
            gizmo.emplace(
                [&editor](const SDEngine::EditorLink::Envelope& envelope) {
                    static_cast<void>(editor->Send(envelope));
                },
                [&scene_holder]() -> SDEngine::Scene::Scene& { return scene_holder.Get(); },
                [&gizmo_models](const SDEngine::AssetRef& reference) {
                    return FindMeshLocalBounds(gizmo_models, reference);
                });
        }
        std::optional<SDEngine::EditorLink::ViewCameraService> camera_service;
        if (editor)
        {
            camera_service.emplace(
                SDEngine::EditorLink::ViewCameraServiceOptions{.test_mode = options.test_mode},
                [&editor](const SDEngine::EditorLink::Envelope& envelope) {
                    static_cast<void>(editor->Send(envelope));
                },
                [&selection_bounds_source] {
                    return selection_bounds_source ? selection_bounds_source() : SDEngine::Bounds{};
                });
        }
        std::optional<SDEngine::EditorLink::ChildWindowSurface> view_surface;
        std::optional<SDEngine::EditorLink::ViewHost> view_host;
        if (embedded)
        {
            view_surface.emplace(**device, **swap_chain);
            view_host.emplace(*view_surface, [&editor](const SDEngine::EditorLink::Envelope& envelope) {
                static_cast<void>(editor->Send(envelope));
            });
            view_host->SetInputQueue(&camera_service->GetInputQueue());
        }
        // 子ウィンドウにつながっていれば、そのスワップチェーン。そうでなければ最上位の窓のもの。
        const auto active_swap_chain = [&]() -> SDEngine::RenderHardwareInterface::SwapChain& {
            return view_surface ? view_surface->GetActiveSwapChain() : **swap_chain;
        };
        if (editor)
        {
            // 入力は、ギズモが先に見る。ギズモの上で押した左ボタンは、クリック選択（FR-SV-04）に渡さない（FR-SV-05）。
            camera_service->SetInputObserver([&](const SDEngine::InputEvent& event) {
                const auto& back_buffer = active_swap_chain().GetCurrentBackBuffer();
                const SDEngine::RenderPipeline::Camera camera = MakeSceneViewCamera(camera_service->GetCamera());
                const bool consumed =
                    gizmo->ConsumesForPicking(event, camera, back_buffer.GetWidth(), back_buffer.GetHeight());
                gizmo->HandleInput(event);
                if (!consumed)
                {
                    picking->HandleInput(event);
                }
            });
        }
        auto frames = SDEngine::RenderHardwareInterface::FrameResources::Create(**device);
        if (!frames)
        {
            SDEngine::LogError(std::format("フレームのリソースを作れない: {}", DescribeHresult(frames.error())));
            return 1;
        }
        // リソースバリアの方式（--barrier-mode。FR-RG-07）。使えない GPU では従来のバリアにする。
        SDEngine::RenderHardwareInterface::BarrierMode barrier_mode = options.barrier_mode;
        if (barrier_mode == SDEngine::RenderHardwareInterface::BarrierMode::Enhanced &&
            !(*device)->SupportsEnhancedBarriers())
        {
            SDEngine::LogWarning("この GPU は Enhanced Barriers を使えないので、従来のバリアを使う");
            barrier_mode = SDEngine::RenderHardwareInterface::BarrierMode::Legacy;
        }
        (*frames)->GetCommandList().SetBarrierMode(barrier_mode);
        SDEngine::LogInfo(std::format(
            "バリアの方式: {}",
            barrier_mode == SDEngine::RenderHardwareInterface::BarrierMode::Enhanced ? "enhanced" : "legacy"));
        auto gpu_timer = SDEngine::RenderGraph::GpuTimer::Create(**device, (*frames)->GetFrameCount());
        if (!gpu_timer)
        {
            SDEngine::LogError(std::format("GPU のタイマを作れない: {}", DescribeHresult(gpu_timer.error())));
            return 1;
        }

        const auto directory = ResolveShaderDirectory(options);
        if (!directory)
        {
            SDEngine::LogError(std::format("シェーダの場所を取得できない: {}", DescribeHresult(directory.error())));
            return 1;
        }
        ReportProgress(editor.get(), "Shaders", 60);
        const auto path = *directory / "Triangle.hlsl";
        SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(path, "VSMain", SDEngine::RenderHardwareInterface::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(path, "PSMain", SDEngine::RenderHardwareInterface::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            SDEngine::LogError(vertex ? pixel.error().message : vertex.error().message);
            return 1;
        }
        auto heap = SDEngine::RenderHardwareInterface::DescriptorHeap::Create(**device);
        if (!heap)
        {
            SDEngine::LogError(std::format("ディスクリプタヒープを作れない: {}", DescribeHresult(heap.error())));
            return 1;
        }
        auto root = SDEngine::RenderHardwareInterface::RootSignature::Create(**device);
        if (!root)
        {
            SDEngine::LogError(std::format("ルートシグネチャを作れない: {}", DescribeHresult(root.error())));
            return 1;
        }
        SDEngine::LogInfo(std::format("シェーダのフォルダ: {}", directory->string()));
        // root と device より先に壊れるよう、この 2 つのあとに宣言する。
        SDEngine::RenderHardwareInterface::PipelineCache pipeline_cache(**device, **root);
        const SDEngine::RenderHardwareInterface::GraphicsPipelineDesc pipeline_desc{
            .vertex = {path.string(), "VSMain"},
            .pixel = {path.string(), "PSMain"},
            .format = (*swap_chain)->GetCurrentBackBuffer().GetFormat()};
        const auto pipeline = pipeline_cache.GetOrCreate(pipeline_desc, *vertex, *pixel);
        if (!pipeline)
        {
            SDEngine::LogError(std::format("描画用の PSO を作れない: {}", DescribeHresult(pipeline.error())));
            return 1;
        }
        // 差し替えが終わったことをログに書く。エディタにつながっていれば Console
        // に届くので、接続中も再コンパイルが動くことを、 統合テストがログで確かめる（FR-PRJ-03）。シェーダは GUID
        // を持たないので、AssetReloaded では知らせない。
        auto hot_reload = SDEngine::RenderPipeline::ShaderHotReload::Create(
            pipeline_cache, *directory, {.on_replaced = [](SDEngine::RenderHardwareInterface::PipelineHandle) {
                SDEngine::LogInfo("[ShaderHotReload] シェーダを再コンパイルして PSO を差し替えた");
            }});
        if (!hot_reload)
        {
            SDEngine::LogError(std::format("シェーダの監視を始められない: {}", DescribeHresult(hot_reload.error())));
            return 1;
        }

        // Assets/ のテクスチャの監視と、GUID で引く GPU のテクスチャの表（FR-PRJ-03）。.meta の追加、削除、移動も
        // この監視で GUID の表に反映する。frames、heap、device より先に壊れるよう、これらのあとに宣言する。
        SDEngine::RenderPipeline::TextureUploader asset_textures(**device, **heap, **frames);
        SDEngine::RenderPipeline::GuidTextureTable guid_textures(asset_textures);
        std::unique_ptr<SDEngine::Asset::TextureReloader> texture_reloader;
        if (project_directory)
        {
            auto reloader = SDEngine::Asset::TextureReloader::Create(*project_directory, asset_registry);
            if (reloader)
            {
                texture_reloader = std::move(*reloader);
            }
            else
            {
                SDEngine::LogWarning(std::format("テクスチャの監視を始められない（ホットリロードしない）: {}",
                                                 DescribeHresult(reloader.error())));
            }
        }

        // 初期化が終わった。エディタはこれを受けて、Connected にする（FR-EDT-13。全体送りができたら FR-EDT-14
        // が移す）。
        std::optional<SDEngine::EditorLink::PixCaptureService> pix_service;
        if (editor)
        {
            const std::string agility_sdk =
                std::format("{}.{}.{}.{}", sdk->major, sdk->minor, sdk->build, sdk->revision);
            if (!editor->SendRuntimeReady({.adapter = std::string((*device)->GetAdapterName()),
                                           .dxr_tier = "",
                                           .debug_layer = enable_debug_layer,
                                           .agility_sdk = agility_sdk}))
            {
                SDEngine::LogError("RuntimeReady を送れない");
            }
            // PIX のキャプチャが使えるかを、エディタに 1 回知らせる（FR-DBG-08）。
            pix_service.emplace(pix_capture, GetCapturesDirectory(options),
                                [&editor](const SDEngine::EditorLink::Envelope& envelope) {
                                    static_cast<void>(editor->Send(envelope));
                                });
            pix_service->SendStatus();
            // ハングの検知の心拍（FR-EDT-15）。メインループの frameIndex を載せる。
            editor->StartHeartbeat();
        }

        // Stats は 10 Hz まで送る（FR-EDT-03）。接続が閉じていて送れないときは、何もしない（切断の扱いは FR-EDT-13
        // 以降）。
        std::optional<SDEngine::EditorLink::StatsSender> stats_sender;
        if (editor)
        {
            stats_sender.emplace([&editor](std::string_view json) { static_cast<void>(editor->SendJson(json)); });
        }
        // Rendering Debugger（FR-DBG-01）。自己登録されたパネルを持ち、エディタとのやり取りを受け持つ。
        SDEngine::DebugPanels debug_panels;
        // 「Memory」パネル（FR-DBG-05）の値の元。トランジェントのプールは、この組み立てにまだ無いので渡さない。
        SDEngine::RenderGraph::SetMemoryPanelSources(device->get(), nullptr);
        // 「Volume」パネル（FR-DBG-06）の値の元。ECS から取り出した RenderScene の Camera の候補と Volume を読む。
        // Default Profile は Render Pipeline Asset（FR-INS-09）のもの（無ければ null）。Camera の候補が変わったら、
        // パネルの定義を作り直す。解除は、この宣言の寿命の終わり。
        SDEngine::RenderPipeline::SetVolumeDebugPanelSource(
            {.scene = &SDEngine::GetRenderExtractContext().scene,
             .default_profile_provider = [&default_volume_profile]() -> const SDEngine::RenderPipeline::VolumeProfile* {
                 return default_volume_profile ? &*default_volume_profile : nullptr;
             },
             .entity_name = [&scene_holder](const SDEngine::Guid& guid) -> std::string {
                 const auto entity = scene_holder.Get().FindEntity(guid);
                 return entity && entity->Has<SDEngine::Scene::EntityInfo>()
                            ? entity->Read<SDEngine::Scene::EntityInfo>().name
                            : std::string();
             },
             .on_definition_changed = [&debug_panels] { debug_panels.MarkChanged(); }});
        struct VolumeDebugPanelReset
        {
            ~VolumeDebugPanelReset()
            {
                SDEngine::RenderPipeline::SetVolumeDebugPanelSource({});
            }
        } volume_debug_panel_reset;
        std::optional<SDEngine::EditorLink::DebugPanelService> debug_service;
        if (editor)
        {
            debug_service.emplace(debug_panels, [&editor](const SDEngine::EditorLink::Envelope& envelope) {
                static_cast<void>(editor->Send(envelope));
            });
        }
        // 次のフレームの絵を PNG に書く問い合わせ（CaptureFrame。FR-EDT-09）。読み戻しのバッファは、最初の依頼で作る。
        std::optional<SDEngine::EditorLink::FrameCaptureService> frame_capture;
        if (editor)
        {
            frame_capture.emplace([&editor](const SDEngine::EditorLink::Envelope& envelope) {
                static_cast<void>(editor->Send(envelope));
            });
        }
        std::unique_ptr<SDEngine::RenderHardwareInterface::ReadbackBuffer> capture_readback;
        // 値の変更（SetFields）から Scene View
        // の絵に出るまでの遅れの測定（NFR-10。--measure-latency）。測る間だけ作る。
        std::optional<SDEngine::LatencyMeasurement> latency;
        if (options.measure_latency_path)
        {
            latency.emplace(*options.measure_latency_path, (*frames)->GetFrameCount());
            sync_receiver.SetCommandAppliedObserver(
                [&latency](int32_t seq, int32_t applied_frame, std::string_view type) {
                    latency->OnCommandApplied(seq, applied_frame, type);
                });
        }
        struct LatencyObserverReset
        {
            SDEngine::EditorLink::SyncReceiver& receiver;

            ~LatencyObserverReset()
            {
                this->receiver.SetCommandAppliedObserver({});
            }
        } latency_observer_reset{sync_receiver};
        // Render Graph Viewer（FR-DBG-04）へのグラフの情報の送信（FR-RG-06）。構成が変わったときだけ送る。
        SDEngine::RenderGraph::RenderGraph frame_graph;
        frame_graph.SetBarrierMode(barrier_mode);
        std::optional<SDEngine::EditorLink::RenderGraphSnapshotSender> render_graph_sender;
        if (editor)
        {
            render_graph_sender.emplace([&editor](const SDEngine::EditorLink::Envelope& envelope) {
                static_cast<void>(editor->Send(envelope));
            });
        }
        // 「Render Graph」パネルの Pass timings の値の元（FR-DBG-03）。窓の描画はまだ Render Graph
        // のパスで実行していないので、 パスの集まりは空のまま（表は空）。解除は、この宣言の寿命の終わり。
        SDEngine::RenderGraph::PassTimingAverager pass_timing_averager(60);
        SDEngine::RenderGraph::SetPassTimingPanelSource(&pass_timing_averager);
        struct PassTimingPanelReset
        {
            ~PassTimingPanelReset()
            {
                SDEngine::RenderGraph::SetPassTimingPanelSource(nullptr);
            }
        } pass_timing_panel_reset;
        using Clock = std::chrono::steady_clock;
        // Display Stats（FR-DBG-02）と Stats イベントの元。GPU 時間は、GPU タイマの結果が読めた（数フレーム遅れる）
        // ときに入れ替え、読めるまでは未計測（負の値）を Stats に渡す。
        SDEngine::FrameStats frame_stats;
        uint64_t last_gpu_timings_frame = 0;
        float latest_gpu_milliseconds = 0.0f;
        bool has_gpu_milliseconds = false;
        SDEngine::RenderPipeline::SetDisplayStatsPanelSource(&frame_stats);
        struct DisplayStatsPanelReset
        {
            ~DisplayStatsPanelReset()
            {
                SDEngine::RenderPipeline::SetDisplayStatsPanelSource(nullptr);
            }
        } display_stats_panel_reset;

        // --gltf のときは、glTF を読めるかの確認とログだけをする（簡易ライティングの表示は FR-RND-01 で無くした）。
        bool gltf_mode = false;
        if (options.gltf_path)
        {
            const std::u8string utf8_path = options.gltf_path->generic_u8string();
            auto model = SDEngine::Asset::ImportGltf(std::string(utf8_path.begin(), utf8_path.end()));
            if (!model)
            {
                SDEngine::LogError(std::format("glTF を読めない: {}", DescribeHresult(model.error())));
                return 1;
            }
            gltf_mode = true;
            SDEngine::LogInfo(std::format("glTF を読んだ: メッシュ {}、マテリアル {}、三角形 {}", model->CountMeshes(),
                                          model->CountMaterials(), model->CountTriangles()));
        }

        // ECS のシーンの描画（FR-ECS-04）。--gltf のときは、描かない。プロジェクトのフォルダが無いとき（メッシュの
        // 参照を引けない）は作らない。RenderExtractSystem
        // は毎フレーム動くので、メッシュとカメラが取り出されたフレームだけ描く。
        std::optional<SceneView> scene_view;
        // Material / Lighting パネル（FR-DBG-07）。Scene View と同じ DebugViewSettings と view_id を読み書きする。
        if (camera_service)
        {
            SDEngine::RenderPipeline::DebugViewSettings& panel_settings = camera_service->GetDebugViewSettings();
            SDEngine::RenderPipeline::SetMaterialDebugPanelSource(&panel_settings, SDEngine::EditorLink::SCENE_VIEW_ID);
            SDEngine::RenderPipeline::SetLightingDebugPanelSource(
                &panel_settings, SDEngine::EditorLink::SCENE_VIEW_ID, [&scene_view] {
                    if (scene_view && scene_view->deferred)
                    {
                        return scene_view->deferred->CollectLightingStats();
                    }
                    return SDEngine::RenderPipeline::LightingStats{};
                });
        }
        struct MaterialLightingPanelReset
        {
            ~MaterialLightingPanelReset()
            {
                SDEngine::RenderPipeline::SetMaterialDebugPanelSource(nullptr, 0);
                SDEngine::RenderPipeline::SetLightingDebugPanelSource(nullptr, 0, {});
            }
        } material_lighting_panel_reset;
        // Material の編集（DocPatch / DocSet。FR-INS-08）。MaterialCache は描画ループの中で遅れて作るので、まだ無い間の
        // 編集は、順番を保ったまま溜めて、作った直後に流す。
        struct PendingMaterialEdit
        {
            SDEngine::Asset::AssetGuid guid;
            std::string path;
            nlohmann::json value;
            std::string yaml;
            bool is_set = false;
        };
        std::vector<PendingMaterialEdit> pending_material_edits;
        const auto apply_material_edit = [&scene_view](const PendingMaterialEdit& edit) {
            if (edit.is_set)
            {
                return scene_view->materials->SetDocument(edit.guid, edit.yaml);
            }
            return scene_view->materials->PatchDocument(edit.guid, edit.path, edit.value);
        };
        const auto queue_material_edit = [&scene_view, &pending_material_edits,
                                          &apply_material_edit](PendingMaterialEdit edit) {
            if (scene_view && scene_view->materials)
            {
                return apply_material_edit(edit);
            }
            // 積む前に、パスと値の形（YAML の読めるか）を確かめる。不正な編集は、ack ではなく BadValue で返す。
            if (edit.is_set)
            {
                if (!SDEngine::Asset::LoadMaterial(edit.yaml))
                {
                    return false;
                }
            }
            else
            {
                SDEngine::Asset::LitMaterialDesc scratch;
                if (!SDEngine::Asset::ApplyMaterialPatch(scratch, edit.path, edit.value))
                {
                    return false;
                }
            }
            pending_material_edits.push_back(std::move(edit));
            return true;
        };
        sync_receiver.SetDocumentEditHandlers(
            [&queue_material_edit, &render_pipeline_asset,
             &asset_registry](const SDEngine::EditorLink::DocPatch& patch) {
                const auto guid = SDEngine::Asset::AssetGuid::Parse(patch.guid);
                if (!guid)
                {
                    return false;
                }
                // Render Pipeline Asset の GUID は、表の拡張子で見分ける。それ以外は Material へ渡す。
                if (const auto asset_path = asset_registry.FindPath(*guid);
                    asset_path && asset_path->ends_with(".renderpipeline"))
                {
                    return render_pipeline_asset.ApplyPatch(patch.path, patch.value);
                }
                return queue_material_edit(PendingMaterialEdit{*guid, patch.path, patch.value, {}, false});
            },
            [&queue_material_edit, &render_pipeline_asset](const SDEngine::EditorLink::DocSet& set) {
                if (set.kind == "RenderPipelineAsset")
                {
                    auto desc = SDEngine::Asset::LoadRenderPipelineAsset(set.body);
                    if (!desc)
                    {
                        SDEngine::LogWarning(std::format("Render Pipeline Asset を読めない: {}", desc.error().message));
                        return false;
                    }
                    render_pipeline_asset.SetDesc(std::move(*desc));
                    return true;
                }
                if (set.kind != "Material")
                {
                    return false;
                }
                const auto guid = SDEngine::Asset::AssetGuid::Parse(set.guid);
                if (!guid)
                {
                    return false;
                }
                return queue_material_edit(PendingMaterialEdit{*guid, {}, {}, set.body, true});
            });
        struct DocumentEditHandlerReset
        {
            SDEngine::EditorLink::SyncReceiver& receiver;

            ~DocumentEditHandlerReset()
            {
                this->receiver.SetDocumentEditHandlers({}, {});
            }
        } document_edit_handler_reset{sync_receiver};
        struct ExtractContextReset
        {
            ~ExtractContextReset()
            {
                SDEngine::RenderExtractContext& context = SDEngine::GetRenderExtractContext();
                context.models = nullptr;
                context.volume_profiles = nullptr;
                context.scene = {};
            }
        } extract_reset;
        // Volume の Profile は、エディタが全体送りで運んだもの（SyncDoc）を、GUID で引く（FR-EDT-14）。
        SDEngine::GetRenderExtractContext().volume_profiles =
            [&sync_receiver](std::string_view reference) -> const SDEngine::RenderPipeline::VolumeProfile* {
            return static_cast<const SDEngine::RenderPipeline::VolumeProfile*>(
                sync_receiver.FindDocument(SDEngine::RenderPipeline::VOLUME_PROFILE_KIND, reference).get());
        };
        if (!gltf_mode && project_directory)
        {
            // 描画の道具（シェーダ、深度）は、描くものが取り出された最初のフレームで作る（何も描かない起動を重くしない）。
            scene_view.emplace(**device, **heap, **frames, asset_registry, *project_directory);
            SDEngine::GetRenderExtractContext().models = &scene_view->library;
            // shortcut: 外すのは終了時の破棄まかせ（その後システムは回らない）。provider
            // を差し替える仕組みが要るとき直す。
            SDEngine::Scene::SetAnimationProvider(&scene_view->animation);
            gizmo_models = &scene_view->library;
            // 環境光の設定が ECS に入るまでの仮の値（簡易ライティング。FR-RND-01 まで）。
            SDEngine::GetRenderExtractContext().scene.ambient = {0.25f, 0.27f, 0.32f};
        }
        selection_bounds_source = [&] {
            return ComputeEditorSelectionBounds(scene_holder, scene_view ? &scene_view->library : nullptr);
        };

        SDEngine::TaskScheduler& scheduler = SDEngine::TaskScheduler::GetCurrent();
        uint32_t frame = 0;
        Clock::time_point previous_frame = Clock::now();
        // エディタに接続を断られたとき（HelloReject）に入る。後片付けをして、この終了コードで終わる（FR-EDT-16）。
        std::optional<int32_t> exit_request;
        while ((*window)->PumpMessages() && (options.frame_count == 0 || frame < options.frame_count))
        {
            const Clock::time_point frame_start = Clock::now();
            if (editor)
            {
                editor->SetHeartbeatFrameIndex(static_cast<int32_t>(frame));
                // フレームの先頭で、ドキュメントの命令を Scene に反映する（Q-EDT-03）。ほかのメッセージの処理は、
                // メッセージを足す要件（FR-EDT-13 以降）が入れる。今は届いたことだけ残す。
                // 反映できなかった命令の ack と全体送り直しは FR-EDT-14。
                editor->ProcessCommands(
                    sync_receiver, static_cast<int32_t>(frame), [&](const SDEngine::EditorLink::Envelope& envelope) {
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
                            const auto& gizmo_back_buffer = active_swap_chain().GetCurrentBackBuffer();
                            gizmo->HandleMessage(envelope, MakeSceneViewCamera(camera_service->GetCamera()),
                                                 gizmo_back_buffer.GetWidth(), gizmo_back_buffer.GetHeight());
                        }
                    });
                if (fault_injector)
                {
                    fault_injector->Apply(scene_holder.Get());
                }
                exit_request = editor->GetExitRequest();
                if (exit_request)
                {
                    break;
                }
                if (const auto reason = editor_lifetime.CheckExit(*editor))
                {
                    SDEngine::LogInfo(SDEngine::EditorLink::DescribeExitReason(*reason));
                    break;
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
                DeclareFrameStructure(frame_graph, active_swap_chain().GetCurrentBackBuffer(), picking.has_value());
                render_graph_sender->Update(frame_graph);
            }
            // Render Pipeline Asset が編集で変わっていたら（DocPatch / DocSet。FR-INS-09）、動きにつながっている
            // Shadows と Default Volume Profile を入れ直す。
            if (render_pipeline_asset.GetRevision() != applied_pipeline_revision)
            {
                applied_pipeline_revision = render_pipeline_asset.GetRevision();
                reload_default_volume_profile();
                if (scene_view && scene_view->deferred)
                {
                    if (auto applied = scene_view->deferred->SetShadowSettings(
                            **device, render_pipeline_asset.GetShadowSettings());
                        !applied)
                    {
                        SDEngine::LogError(std::format("影の設定を反映できない: {}", DescribeHresult(applied.error())));
                    }
                }
            }
            // 段階の続きの再開と、システムの実行は SystemRunner
            // が段階の順に行う。シェーダの差し替えは、その前（D-ENG-55）。
            scheduler.BeginFrame();
            (*hot_reload)->Update();
            // コマ送りのフレームの経過時間（STEP_DELTA_SECONDS）は、SystemRunner が FrameAdvance::is_step で渡す。
            system_runner.Run(scene_holder.Get(), play_controller.BeginFrame());
            previous_frame = frame_start;
            // エディタのビューは、ECS のカメラではなく、Scene View のカメラで描く（FR-SV-03）。
            if (camera_service && !gltf_mode)
            {
                SDEngine::GetRenderExtractContext().scene.camera =
                    SDEngine::RenderPipeline::RenderCamera{.camera = MakeSceneViewCamera(camera_service->GetCamera())};
            }

            SDEngine::RenderHardwareInterface::SwapChain& output = active_swap_chain();
            SDEngine::RenderHardwareInterface::Texture& back_buffer = output.GetCurrentBackBuffer();
            // GPU の差し替えを記録したフレームのコマンドを出し終えてから、エディタに知らせる（AssetReloaded）。
            std::vector<std::string> reloaded_guids;
            bool capture_in_flight = false;
            // 依頼があれば、このフレームのコマンドを記録する前に PIX のキャプチャを始める（FR-DBG-08）。
            pix_capture.OnFrameBegin();
            auto recorded = (*frames)->BeginFrame();
            if (recorded)
            {
                SDEngine::RenderHardwareInterface::CommandList& commands = (*frames)->GetCommandList();
                if (const auto timed = (*gpu_timer)->BeginFrame(commands); !timed)
                {
                    SDEngine::LogError(
                        std::format("GPU のタイムスタンプを読めない: {}", DescribeHresult(timed.error())));
                    return 1;
                }
                asset_textures.Collect();
                if (picking && scene_view)
                {
                    PollPicking(*picking, *scene_view);
                }
                if (texture_reloader)
                {
                    for (const SDEngine::Asset::ReloadedTexture& texture : texture_reloader->Update())
                    {
                        const auto replaced = guid_textures.Replace(texture.guid, texture.image);
                        if (!replaced)
                        {
                            SDEngine::LogError(std::format("{} を GPU に載せられない: {}", texture.path,
                                                           DescribeHresult(replaced.error())));
                            continue;
                        }
                        SDEngine::LogInfo(std::format("テクスチャを読み直した: {}", texture.path));
                        reloaded_guids.push_back(texture.guid.ToString());
                    }
                }
                // ECS のシーンを描くフレームか（メッシュとカメラが取り出されている）。
                const bool draws_scene = !gltf_mode && scene_view &&
                                         !SDEngine::GetRenderExtractContext().scene.meshes.empty() &&
                                         SDEngine::GetRenderExtractContext().scene.camera;
                commands.ClearRenderTarget(back_buffer, draws_scene ? SCENE_CLEAR_COLOR : CLEAR_COLOR);
                // エディタのビューは、メッシュが 0 件でも描く（グリッド、アイコン、クリック選択の ID バッファのため。
                // ライトだけのシーンでも、アイコンを選べ、背景のクリックで選択を解除できる。FR-SV-04）。
                if (!gltf_mode && scene_view && SDEngine::GetRenderExtractContext().scene.camera &&
                    (!SDEngine::GetRenderExtractContext().scene.meshes.empty() || editor != nullptr))
                {
                    if (!scene_view->renderer)
                    {
                        SDEngine::RenderHardwareInterface::CreateDefaultSamplers(**device, **heap);
                        auto deferred = SDEngine::RenderPipeline::DeferredRenderer::Create(
                            **device, **heap, **frames, back_buffer.GetFormat(),
                            render_pipeline_asset.GetShadowSettings());
                        if (!deferred)
                        {
                            SDEngine::LogError(
                                std::format("Deferred 描画を作れない: {}", DescribeHresult(deferred.error())));
                            return 1;
                        }
                        auto materials = SDEngine::RenderPipeline::MaterialCache::Create(
                            scene_view->textures, asset_registry, project_directory.value_or(std::filesystem::path()));
                        auto graph_pool = SDEngine::RenderGraph::TransientResourcePool::Create(**device, **heap);
                        if (!materials || !graph_pool)
                        {
                            SDEngine::LogError(std::string("マテリアルの表かグラフのプールを作れない"));
                            return 1;
                        }
                        scene_view->deferred = std::move(*deferred);
                        scene_view->materials = std::move(*materials);
                        for (const PendingMaterialEdit& edit : pending_material_edits)
                        {
                            static_cast<void>(apply_material_edit(edit));
                        }
                        pending_material_edits.clear();
                        scene_view->graph_pool = std::move(*graph_pool);
                        auto renderer =
                            SDEngine::RenderPipeline::EditorMeshRenderer::Create(**device, **heap, **frames);
                        if (!renderer)
                        {
                            SDEngine::LogError(
                                std::format("簡易描画を作れない: {}", DescribeHresult(renderer.error())));
                            return 1;
                        }
                        auto depth = SDEngine::RenderHardwareInterface::Texture::CreateDepthStencil(
                            **device, back_buffer.GetWidth(), back_buffer.GetHeight());
                        if (!depth)
                        {
                            SDEngine::LogError(std::format("深度を作れない: {}", DescribeHresult(depth.error())));
                            return 1;
                        }
                        scene_view->renderer = std::move(*renderer);
                        scene_view->depth = std::move(*depth);
                    }
                    if (!EnsureDepthSize(**device, **frames, scene_view->depth, back_buffer))
                    {
                        return 1;
                    }
                    scene_view->textures.Collect();
                    scene_view->uploader.Collect();
                    // 載せられなかったモデルは ModelLibrary がログに書き、そのモデルの項目は描かない。
                    if (!scene_view->library.UploadPending(scene_view->uploader))
                    {
                        SDEngine::LogWarning("GPU に載せられなかったモデルがある（そのモデルは描かない）");
                    }
                    // D-RND-01 のパス（Depth Prepass、GBuffer、Deferred Lighting、仮の出力）を、Render Graph
                    // で実行する。
                    {
                        const SDEngine::RenderPipeline::RenderScene& render_scene =
                            SDEngine::GetRenderExtractContext().scene;
                        SDEngine::RenderGraph::RenderGraph& scene_graph = scene_view->graph;
                        scene_graph.Reset();
                        const SDEngine::RenderGraph::TextureHandle output_handle = scene_graph.ImportTexture(
                            "Back Buffer",
                            {.width = back_buffer.GetWidth(),
                             .height = back_buffer.GetHeight(),
                             .format = back_buffer.GetFormat(),
                             .initial_state = SDEngine::RenderHardwareInterface::ResourceState::RenderTarget,
                             .final_state = SDEngine::RenderHardwareInterface::ResourceState::RenderTarget});
                        scene_graph.SetImportedTexture(output_handle, back_buffer);
                        // 描画モードとデバッグ表示（FR-SV-08）。エディタにつないでいないときは、Shaded と None。
                        SDEngine::RenderPipeline::RenderView render_view = SDEngine::RenderPipeline::MakeRenderView(
                            render_scene, back_buffer.GetWidth(), back_buffer.GetHeight(), scene_view->depth.get());
                        if (camera_service)
                        {
                            const SDEngine::RenderPipeline::DebugViewSettings& debug_view_settings =
                                camera_service->GetDebugViewSettings();
                            render_view.draw_mode =
                                debug_view_settings.GetDrawMode(SDEngine::EditorLink::SCENE_VIEW_ID);
                            render_view.debug_view_mode =
                                debug_view_settings.GetDebugViewMode(SDEngine::EditorLink::SCENE_VIEW_ID);
                        }
                        scene_view->deferred->Render(scene_graph, render_scene, render_view,
                                                     scene_view->library.GetGpuModels(), *scene_view->materials,
                                                     output_handle);
                        scene_graph.Compile();
                        scene_view->graph_markers.ClearRecords();
                        if (const auto executed = scene_graph.Execute(*scene_view->graph_pool, commands,
                                                                      scene_view->graph_markers, **gpu_timer);
                            !executed)
                        {
                            SDEngine::LogError(std::format("シーンを描けない: {}", DescribeHresult(executed.error())));
                            return 1;
                        }
                    }
                    // Gizmos メニューの値（FR-SV-06）。エディタにつないでいないときは、すべてオン。
                    const SDEngine::EditorLink::ViewOptions view_options =
                        camera_service ? camera_service->GetViewOptions() : SDEngine::EditorLink::ViewOptions{};
                    // クリック選択の ID バッファ（FR-SV-04）。Editor Overlay より前。頼みがあるフレームだけ描く。
                    if (picking)
                    {
                        RenderPicking(*picking, *scene_view, **device, **heap, **frames,
                                      SDEngine::GetRenderExtractContext().scene, scene_holder.Get().GetId(),
                                      back_buffer, camera_service ? camera_service->GetCamera().GetDistance() : 10.0f,
                                      view_options.show_icons);
                    }
                    // エディタのビューには、グリッド、選択アウトライン、アイコン、Stats を足す（FR-SV-02）。
                    // CaptureFrame の editorOverlay が false のフレームは、足さずに書く（D-EDT-16。FR-EDT-15
                    // の再起動の前後の画像は、 フレームごとに変わる Stats を含めずに比べる）。
                    const bool capture_without_overlay =
                        frame_capture && frame_capture->HasPending() && !frame_capture->GetPending().editor_overlay;
                    if (editor != nullptr && !scene_view->overlay_failed && !capture_without_overlay)
                    {
                        if (!scene_view->overlay)
                        {
                            auto overlay = SDEngine::RenderPipeline::EditorOverlay::Create(
                                **device, **heap, **frames, scene_view->textures, back_buffer.GetFormat());
                            if (overlay)
                            {
                                scene_view->overlay = std::move(*overlay);
                            }
                            else
                            {
                                scene_view->overlay_failed = true;
                                SDEngine::LogError(std::format("エディタ用の表示を作れない（出さない）: {}",
                                                               DescribeHresult(overlay.error())));
                            }
                        }
                        if (scene_view->overlay)
                        {
                            // Gizmos メニューの Grid、Icons、Volume（FR-SV-06、FR-SV-07）。オフなら描かない。
                            const SDEngine::RenderPipeline::EditorOverlayOptions overlay_options{
                                .draw_grid = view_options.show_grid,
                                .draw_icons = view_options.show_icons,
                                .draw_volumes = view_options.show_volume,
                                .stats = &frame_stats,
                                .imgui_client = gizmo ? &*gizmo : nullptr};
                            const SDEngine::RenderPipeline::RenderScene& render_scene =
                                SDEngine::GetRenderExtractContext().scene;
                            scene_view->overlay->RenderOverlay(render_scene, scene_view->library.GetGpuModels(),
                                                               *scene_view->renderer, back_buffer, *scene_view->depth,
                                                               overlay_options);
                            scene_view->overlay->RenderImGui(render_scene, back_buffer, overlay_options);
                        }
                    }
                }
                else
                {
                    commands.SetDescriptorHeaps(**heap);
                    commands.SetPipeline(**root, pipeline_cache.Get(*pipeline), back_buffer);
                    commands.SetRootConstants(VERTICES);
                    commands.SetViewportAndScissor(back_buffer.GetWidth(), back_buffer.GetHeight());
                    commands.Draw(3);
                }
                // CaptureFrame
                // の依頼があれば、描き終えた絵を読み戻しのバッファに写す（editorOverlay が false
                // なら、エディタ用の表示は描いていない）。
                if (frame_capture && frame_capture->HasPending())
                {
                    if (!capture_readback || capture_readback->GetWidth() != back_buffer.GetWidth() ||
                        capture_readback->GetHeight() != back_buffer.GetHeight())
                    {
                        capture_readback.reset();
                        auto created = SDEngine::RenderHardwareInterface::ReadbackBuffer::Create(**device, back_buffer);
                        if (created)
                        {
                            capture_readback = std::move(*created);
                        }
                    }
                    if (capture_readback)
                    {
                        commands.CopyTextureToReadback(back_buffer, *capture_readback);
                        capture_in_flight = true;
                    }
                    else
                    {
                        frame_capture->Fail("読み戻しのバッファを作れない");
                    }
                }
                // 遅れの測定: 描き終えた絵の中央の画素を読み戻しに写す（GPU の完了は待たない）。
                if (latency)
                {
                    latency->RecordCopy(**device, **frames, commands, back_buffer, static_cast<int32_t>(frame));
                }
                // 描くシーンが無くて、ID バッファを描けなかった頼みは、何も選べないものとして返す（応答を待たせない）。
                if (picking && picking->HasPending())
                {
                    CancelPendingPicks(*picking);
                }
                commands.Transition(back_buffer, RESOURCE_STATE_PRESENT);
                (*gpu_timer)->EndFrame(commands);
                recorded = (*frames)->EndFrame();
            }
            if (recorded)
            {
                recorded = output.Present();
                if (!recorded && view_host && view_surface->IsAttached())
                {
                    // 埋め込みの描き先が使えなくなっても、ランタイムは止めない。エディタが ViewAttach を送り直す。
                    SDEngine::LogError(
                        std::format("子ウィンドウに Present できない: {}", DescribeHresult(recorded.error())));
                    view_host->ReportLost("PresentFailed");
                    recorded = {};
                }
                if (recorded && editor)
                {
                    for (std::string& guid : reloaded_guids)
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
                SDEngine::LogError(std::format("フレーム {} を描けない: {}", frame, DescribeHresult(recorded.error())));
                return 1;
            }
            if (latency)
            {
                latency->Poll(**frames);
            }
            if (capture_in_flight)
            {
                WriteCapturedFrame(**frames, *capture_readback, *frame_capture);
            }
            // 「Render Graph」パネルの Pass timings（FR-DBG-03）。GpuTimer
            // が読めた最新のフレームだけ足す（同じ読み戻しは数えない）。
            pass_timing_averager.AddFrame((*gpu_timer)->GetTimingsFrame(), (*gpu_timer)->GetPassTimings(),
                                          (*gpu_timer)->GetFrameMilliseconds());
            // CPU 時間は、メインループ 1 回の初めから Present を呼び終えるまで（Present の待ちを含む。FR-DBG-02）。
            const std::chrono::duration<float, std::milli> cpu_time = Clock::now() - frame_start;
            if (const uint64_t timings_frame = (*gpu_timer)->GetTimingsFrame();
                timings_frame != 0 && timings_frame > last_gpu_timings_frame)
            {
                last_gpu_timings_frame = timings_frame;
                latest_gpu_milliseconds = static_cast<float>((*gpu_timer)->GetFrameMilliseconds());
                has_gpu_milliseconds = true;
            }
            frame_stats.AddFrame({.cpu_milliseconds = cpu_time.count(), .gpu_milliseconds = latest_gpu_milliseconds});
            if (stats_sender)
            {
                stats_sender->Update(
                    Clock::now(),
                    SDEngine::EditorLink::StatsSample{
                        .fps = frame_stats.GetFps(),
                        .cpu_ms = frame_stats.GetCpuMilliseconds(),
                        .gpu_ms = has_gpu_milliseconds ? frame_stats.GetGpuMilliseconds() : -1.0f,
                        .debug_layer_enabled = enable_debug_layer,
                        .debug_layer_error_count = static_cast<int32_t>((*device)->GetDebugErrorCount())});
            }
            ++frame;
            if (embedded && !view_surface->IsAttached())
            {
                // 描き先が無い（最上位の窓は隠れている）あいだは、空回りしない。
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }

        // スワップチェーンが使っているバッファを GPU が終えてから壊す。
        if (const auto waited = (*frames)->WaitIdle(); !waited)
        {
            SDEngine::LogError(std::format("終わりの GPU の待ちに失敗した: {}", DescribeHresult(waited.error())));
            return 1;
        }
        if (latency)
        {
            // 100 組そろう前に終わったときも、あるぶんを残す。
            latency->Poll(**frames);
            latency->WriteOutput();
        }
        guid_textures.Clear();
        asset_textures.Collect();
        if (scene_view)
        {
            scene_view->library.ReleaseAll(scene_view->uploader);
            scene_view->uploader.Collect();
            scene_view->textures.Collect();
        }
        const uint32_t errors = (*device)->GetDebugErrorCount();
        const uint32_t warnings = (*device)->GetDebugWarningCount();
        SDEngine::LogInfo(std::format("描いたフレーム: {}", frame));
        LogMemoryUsage(**device);
        SDEngine::LogInfo(std::format("Debug Layer: エラー {}、警告 {}", errors, warnings));
        if (exit_request)
        {
            return *exit_request;
        }
        // Debug Layer のエラーと警告を 0 にする決まり（NFR-02）を、RunTests.bat が終了コードで確かめる。
        return errors + warnings == 0 ? 0 : 1;
    }
}

int main(int argc, char** argv)
{
    // 捕まえていない例外の内容をログに残す（D-ENG-24）。ほかの処理より先に登録する。
    SDEngine::InstallTerminateHandler();
    // メモリの確保に失敗したら、その場所でログを書いて終える（D-ENG-49）。
    SDEngine::InstallOutOfMemoryHandler();

    // UTF-8 モードでも、コンソールの出力のコードページは変わらない。
    // 日本語のログが化けないよう UTF-8 にし、終わるときに元へ戻す（D-ENG-43）。
    // コンソールは起動した cmd や PowerShell と共有しているため。
    const UINT original_console_code_page = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);

    // WIC を使う画像の読み書きのため、COM(MTA) を終わりまで初期化しておく。
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    // マニフェストが付いていないと、日本語のパスが OS の既定の文字コードで壊れる。
    // 気づかずに進まないよう、ここで止める（D-ENG-21）。
    SDEngine::Check(GetACP() == CP_UTF8, "UTF-8 モードで動いていない（Cpp.Utf8.manifest が埋め込まれていない）");

    // 非同期処理のスケジューラ。作ったスレッドがメインスレッドになる（D-ENG-55）。
    SDEngine::TaskScheduler scheduler;

    std::vector<std::string_view> arguments;
    for (int32_t index = 1; index < argc; ++index)
    {
        arguments.emplace_back(argv[index]);
    }
    int32_t exit_code = SDEngine::ExitCode::FAIL;
    if (const auto options = SDEngine::ParseCommandLine(arguments))
    {
        exit_code = Run(*options);
    }
    else
    {
        SDEngine::LogError(options.error());
        exit_code = SDEngine::ExitCode::BAD_ARGUMENTS;
    }

    if (SUCCEEDED(com_result))
    {
        CoUninitialize();
    }
    SetConsoleOutputCP(original_console_code_page);
    return exit_code;
}

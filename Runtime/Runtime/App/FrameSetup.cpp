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
#include "Runtime/ExitCodes.h"
#include "Runtime/ImageComparison.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/TestScenes.h"
#include "Runtime/VariantComparison.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/FrameLoop.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/App/FrameSetup.h"

namespace SDEngine::App
{
    // 今のフレームの描画の構成（クリア → シーン。バックバッファへ描く）を、Render Graph に宣言して Compile する。
    // 描画の実行はまだ Render Graph を通していない（RenderPipeline の要件で置き換える）ので、execute は空。
    // Render Graph Viewer へグラフの情報を送る元にする。
    // with_picking のときは、クリック選択の ID バッファの描画と読み戻しを、Editor Overlay の前に足す
    // （ID テクスチャへの書き込み → 読み戻しの読み取り）。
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

    namespace
    {
        // HDR Output を、Game View の子ウィンドウか単独ウィンドウのスワップチェーンに入れる。
        // Scene View は SDR のまま。HDR の表示でないか、切り替えに失敗したら、警告を 1 回出して SDR のままにする。
        // 子ウィンドウは付け直すと SDR で作り直されるので、毎フレーム、今の色空間と比べる。
        void ApplyHdrOutput(FrameContext& context)
        {
            using RenderHardwareInterface::OutputColorSpace;
            SceneViewTools& view_tools = context.view_tools;
            RenderHardwareInterface::SwapChain* target = nullptr;
            if (view_tools.game_surface)
            {
                if (view_tools.game_surface->IsAttached())
                {
                    target = &view_tools.game_surface->GetActiveSwapChain();
                }
            }
            // shortcut: 単独ウィンドウは、バックバッファへ書く PSO を作る前（シーンの描画を作る前）にだけ切り替える,
            // 実行中に切り替えるときは、その PSO を全部作り直す。
            else if (!view_tools.view_surface && !context.render.gltf_mode && context.render.scene_view &&
                     !context.render.scene_view->deferred)
            {
                target = context.graphics.swap_chain.get();
            }
            if (target == nullptr)
            {
                return;
            }
            OutputColorSpace desired = OutputColorSpace::Sdr;
            switch (context.scene.render_pipeline_asset.GetDesc().hdr_output)
            {
            case Asset::HdrOutput::Off:
                break;
            case Asset::HdrOutput::Hdr10:
                desired = OutputColorSpace::Hdr10;
                break;
            case Asset::HdrOutput::ScRgb:
                desired = OutputColorSpace::ScRgb;
                break;
            }
            if (target->GetOutputColorSpace() == desired ||
                (context.hdr_failed_target == target && context.hdr_failed_space == desired))
            {
                return;
            }
            if (desired != OutputColorSpace::Sdr && !target->IsHdrDisplay())
            {
                LogWarning("HDR Output: HDR の表示ではないので、SDR のまま出す");
            }
            else if (const auto switched = target->SetOutputColorSpace(desired); !switched)
            {
                LogWarning(std::format("HDR Output: 出力の色空間を切り替えられないので、今のまま出す: {}",
                                       DescribeHresult(switched.error())));
            }
            else
            {
                return;
            }
            context.hdr_failed_target = target;
            context.hdr_failed_space = desired;
        }
    } // namespace

    void ApplyPipelineAssetChange(FrameContext& context)
    {
        SceneSource& scene = context.scene;
        // Render Pipeline Asset が編集で変わっていたら（DocPatch / DocSet）、動きにつながっている
        // Shadows と Default Volume Profile を入れ直す。
        if (scene.render_pipeline_asset.GetRevision() != scene.applied_pipeline_revision)
        {
            scene.applied_pipeline_revision = scene.render_pipeline_asset.GetRevision();
            ReloadDefaultVolumeProfile(scene);
            if (context.render.scene_view && context.render.scene_view->deferred)
            {
                const auto applied = context.render.scene_view->deferred->SetShadowSettings(
                    *context.graphics.device, scene.render_pipeline_asset.GetShadowSettings());
                if (!applied)
                {
                    LogError(std::format("影の設定を反映できない: {}", DescribeHresult(applied.error())));
                }
                const auto diffuse = context.render.scene_view->deferred->SetDiffuseModel(
                    *context.graphics.device, scene.render_pipeline_asset.GetDiffuseModel());
                if (!diffuse)
                {
                    LogError(std::format("拡散項の設定を反映できない: {}", DescribeHresult(diffuse.error())));
                }
                const auto& pipeline_desc = scene.render_pipeline_asset.GetDesc();
                context.render.scene_view->deferred->SetToonScreenSpaceReceive(pipeline_desc.toon_receive_ssao,
                                                                               pipeline_desc.toon_receive_ssr);
                context.render.scene_view->deferred->SetRendererFeatures(pipeline_desc.renderer_features);
            }
        }
        ApplyHdrOutput(context);
    }

    std::optional<int32_t> CreateSceneRenderer(FrameContext& context, RenderHardwareInterface::Texture& back_buffer)
    {
        GraphicsContext& graphics = context.graphics;
        SceneSource& scene = context.scene;
        SceneRender& render = context.render;
        RenderHardwareInterface::CreateDefaultSamplers(*graphics.device, *graphics.heap);
        auto deferred = RenderPipeline::DeferredRenderer::Create(*graphics.device, *graphics.heap, *graphics.frames,
                                                                 back_buffer.GetFormat(),
                                                                 scene.render_pipeline_asset.GetShadowSettings());
        if (!deferred)
        {
            LogError(std::format("Deferred 描画を作れない: {}", DescribeHresult(deferred.error())));
            return 1;
        }
        (*deferred)->SetSurfaceCacheTraceMode(graphics.surface_cache_trace);
        if (const auto diffuse =
                (*deferred)->SetDiffuseModel(*graphics.device, scene.render_pipeline_asset.GetDiffuseModel());
            !diffuse)
        {
            LogError(std::format("拡散項の設定を反映できない: {}", DescribeHresult(diffuse.error())));
            return 1;
        }
        const auto& pipeline_desc = scene.render_pipeline_asset.GetDesc();
        (*deferred)->SetToonScreenSpaceReceive(pipeline_desc.toon_receive_ssao, pipeline_desc.toon_receive_ssr);
        (*deferred)->SetRendererFeatures(pipeline_desc.renderer_features);
        // Volume のデバッグパネルと同じ出所の Default Profile を、Volume のブレンドに渡す。
        (*deferred)->SetDefaultVolumeProfileProvider([&scene]() -> const RenderPipeline::VolumeProfile* {
            return scene.default_volume_profile ? &*scene.default_volume_profile : nullptr;
        });
        auto materials =
            RenderPipeline::MaterialCache::Create(render.scene_view->textures, scene.asset_registry,
                                                  scene.project_directory.value_or(std::filesystem::path()));
        auto graph_pool = RenderGraph::TransientResourcePool::Create(*graphics.device, *graphics.heap);
        auto game_graph_pool = RenderGraph::TransientResourcePool::Create(*graphics.device, *graphics.heap);
        if (!materials || !graph_pool || !game_graph_pool)
        {
            LogError("マテリアルの表かグラフのプールを作れない");
            return 1;
        }
        render.scene_view->deferred = std::move(*deferred);
        render.scene_view->materials = std::move(*materials);
        render.scene_view->particle_materials = std::make_unique<RenderPipeline::ParticleMaterialCache>(
            *render.scene_view->materials, scene.asset_registry,
            scene.project_directory.value_or(std::filesystem::path()));
        render.scene_view->asset_loader.SetMaterials(render.scene_view->materials.get(),
                                                     render.scene_view->particle_materials.get());
        // 描画が始まる前に届いた Material の編集を、順番どおりに流す。
        for (const PendingMaterialEdit& edit : render.pending_material_edits)
        {
            render.ApplyMaterialEdit(edit);
        }
        render.pending_material_edits.clear();
        render.scene_view->graph_pool = std::move(*graph_pool);
        render.scene_view->game_graph_pool = std::move(*game_graph_pool);
        // グラフの既定は有効なので、起動の引数の値を当てる。当てないと、引数なしでも Compute のキューに載る。
        // Reset は、この設定を残す。
        render.scene_view->graph.SetAsyncComputeEnabled(graphics.async_compute);
        render.scene_view->game_graph.SetAsyncComputeEnabled(graphics.async_compute);

        auto renderer = RenderPipeline::EditorMeshRenderer::Create(*graphics.device, *graphics.heap, *graphics.frames);
        if (!renderer)
        {
            LogError(std::format("簡易描画を作れない: {}", DescribeHresult(renderer.error())));
            return 1;
        }
        auto depth = RenderHardwareInterface::Texture::CreateDepthStencil(*graphics.device, back_buffer.GetWidth(),
                                                                          back_buffer.GetHeight());
        if (!depth)
        {
            LogError(std::format("深度を作れない: {}", DescribeHresult(depth.error())));
            return 1;
        }
        render.scene_view->renderer = std::move(*renderer);
        render.scene_view->depth = std::move(*depth);
        return std::nullopt;
    }

    void SendTextInput(FrameContext& context)
    {
        const Scene::PlayInput& play_input = context.scene.play_input;
        HWND__* game_view_window =
            context.view_tools.game_surface ? context.view_tools.game_surface->GetWindowHandle() : nullptr;
        HWND__* player_window = context.graphics.window ? context.graphics.window->GetHandle() : nullptr;
        UpdateTextInput(context.text_input_bridge,
                        ChooseTextInputWindow(context.is_player, player_window, game_view_window),
                        play_input.text_input_request, context.debug.debug_overlay.WantsKeyboard());
        if (context.options.test_mode)
        {
            LogTextEvents(play_input.text_events);
        }
    }
} // namespace SDEngine::App

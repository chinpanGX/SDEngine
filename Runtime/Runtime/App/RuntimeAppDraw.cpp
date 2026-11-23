#include "Runtime/App/RuntimeApp.h"

#include <array>
#include <format>

#include "Core/Log.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/EditorMeshRenderer.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/RenderView.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/FrameSetup.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/RenderExtractSystem.h"

namespace SDEngine::App
{
    namespace
    {
        constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
        // ECS のシーンを描くときの背景。ヘッドレスのテストシーン（TestScenes.cpp の DEFAULT_CLEAR_COLOR）と同じにする
        // （接続して描いた絵と、単体で描いた絵を比べる。FR-EDT-09）。
        constexpr std::array<float, 4> SCENE_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
        constexpr std::array<float, 24> VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                    0,      0,     1, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};
        // D3D12_RESOURCE_STATE_PRESENT。Runtime.exe では d3d12.h を読まないため（cpp-runtime.md）。
        constexpr uint32_t RESOURCE_STATE_PRESENT = 0;
    } // namespace

    std::optional<int32_t> RuntimeApp::RecordCommands(RenderHardwareInterface::CommandList& commands,
                                                      RenderHardwareInterface::Texture& back_buffer)
    {
        if (const auto begun = gpu_timer->BeginFrame(commands); !begun)
        {
            LogError(std::format("GPU のタイムスタンプを読めない: {}", DescribeHresult(begun.error())));
            return 1;
        }
        asset_textures->Collect();
        if (picking && scene_view)
        {
            PollPicking(*picking, *scene_view);
        }
        if (texture_reloader)
        {
            for (const Asset::ReloadedTexture& texture : texture_reloader->Update())
            {
                if (const auto replaced = guid_textures->Replace(texture.guid, texture.image); !replaced)
                {
                    LogError(
                        std::format("{} を GPU に載せられない: {}", texture.path, DescribeHresult(replaced.error())));
                    continue;
                }
                LogInfo(std::format("テクスチャを読み直した: {}", texture.path));
                reloaded_guids.push_back(texture.guid.ToString());
            }
        }

        // ECS のシーンを描くフレームか（メッシュとカメラが取り出されている）。
        const auto& scene = GetRenderExtractContext().scene;
        const bool draws_scene = !gltf_mode && scene_view && !scene.meshes.empty() && scene.camera;
        commands.ClearRenderTarget(back_buffer, draws_scene ? SCENE_CLEAR_COLOR : CLEAR_COLOR);
        // エディタのビューは、メッシュが 0 件でも描く（グリッド、アイコン、クリック選択の ID バッファのため。
        // ライトだけのシーンでも、アイコンを選べ、背景のクリックで選択を解除できる。FR-SV-04）。
        if (!gltf_mode && scene_view && scene.camera && (!scene.meshes.empty() || editor != nullptr))
        {
            if (const auto code = DrawSceneView(commands, back_buffer))
            {
                return code;
            }
        }
        else
        {
            commands.SetDescriptorHeaps(*heap);
            commands.SetPipeline(*root, pipeline_cache->Get(pipeline), back_buffer);
            commands.SetRootConstants(VERTICES);
            commands.SetViewportAndScissor(back_buffer.GetWidth(), back_buffer.GetHeight());
            commands.Draw(3);
        }
        RecordCapture(commands, back_buffer);
        // 遅れの測定: 描き終えた絵の中央の画素を読み戻しに写す（GPU の完了は待たない）。
        if (latency)
        {
            latency->RecordCopy(*device, *frames, commands, back_buffer, frame);
        }
        // 描くシーンが無くて、ID バッファを描けなかった頼みは、何も選べないものとして返す（応答を待たせない）。
        if (picking && picking->HasPending())
        {
            CancelPendingPicks(*picking);
        }
        commands.Transition(back_buffer, RESOURCE_STATE_PRESENT);
        gpu_timer->EndFrame(commands);
        return std::nullopt;
    }

    std::optional<int32_t> RuntimeApp::DrawSceneView(RenderHardwareInterface::CommandList& commands,
                                                     RenderHardwareInterface::Texture& back_buffer)
    {
        if (!scene_view->renderer)
        {
            if (const auto code = CreateSceneRenderer(back_buffer))
            {
                return code;
            }
        }
        if (!EnsureDepthSize(*device, *frames, scene_view->depth, back_buffer))
        {
            return 1;
        }
        scene_view->textures.Collect();
        scene_view->uploader.Collect();
        // 載せられなかったモデルは ModelLibrary がログに書き、そのモデルの項目は描かない。
        if (!scene_view->library.UploadPending(scene_view->uploader))
        {
            LogWarning("GPU に載せられなかったモデルがある（そのモデルは描かない）");
        }
        if (const auto code = ExecuteSceneGraph(commands, back_buffer))
        {
            return code;
        }
        // Gizmos メニューの値（FR-SV-06）。エディタにつないでいないときは、すべてオン。
        const EditorLink::ViewOptions view_options =
            camera_service ? camera_service->GetViewOptions() : EditorLink::ViewOptions{};
        const auto& scene = GetRenderExtractContext().scene;
        // クリック選択の ID バッファ（FR-SV-04）。Editor Overlay より前。頼みがあるフレームだけ描く。
        if (picking)
        {
            RenderPicking(*picking, *scene_view, *device, *heap, *frames, scene, scene_holder.Get().GetId(),
                          back_buffer, camera_service ? camera_service->GetCamera().GetDistance() : 10.0f,
                          view_options.show_icons);
        }
        // エディタのビューには、グリッド、選択アウトライン、アイコン、Stats を足す（FR-SV-02）。
        // CaptureFrame の editorOverlay が false のフレームは、足さずに書く（D-EDT-16。FR-EDT-15
        // の再起動の前後の画像は、フレームごとに変わる Stats を含めずに比べる）。
        const bool capture_without_overlay =
            frame_capture && frame_capture->HasPending() && !frame_capture->GetPending().editor_overlay;
        if (editor != nullptr && !scene_view->overlay_failed && !capture_without_overlay)
        {
            DrawEditorOverlay(back_buffer, view_options);
        }
        return std::nullopt;
    }

    std::optional<int32_t> RuntimeApp::CreateSceneRenderer(RenderHardwareInterface::Texture& back_buffer)
    {
        RenderHardwareInterface::CreateDefaultSamplers(*device, *heap);
        auto deferred = RenderPipeline::DeferredRenderer::Create(*device, *heap, *frames, back_buffer.GetFormat(),
                                                                 render_pipeline_asset.GetShadowSettings());
        if (!deferred)
        {
            LogError(std::format("Deferred 描画を作れない: {}", DescribeHresult(deferred.error())));
            return 1;
        }
        auto materials = RenderPipeline::MaterialCache::Create(scene_view->textures, asset_registry,
                                                               project_directory.value_or(std::filesystem::path()));
        auto graph_pool = RenderGraph::TransientResourcePool::Create(*device, *heap);
        if (!materials || !graph_pool)
        {
            LogError("マテリアルの表かグラフのプールを作れない");
            return 1;
        }
        scene_view->deferred = std::move(*deferred);
        scene_view->materials = std::move(*materials);
        // 描画が始まる前に届いた Material の編集を、順番どおりに流す。
        for (const PendingMaterialEdit& edit : pending_material_edits)
        {
            ApplyMaterialEdit(edit);
        }
        pending_material_edits.clear();
        scene_view->graph_pool = std::move(*graph_pool);

        auto renderer = RenderPipeline::EditorMeshRenderer::Create(*device, *heap, *frames);
        if (!renderer)
        {
            LogError(std::format("簡易描画を作れない: {}", DescribeHresult(renderer.error())));
            return 1;
        }
        auto depth = RenderHardwareInterface::Texture::CreateDepthStencil(*device, back_buffer.GetWidth(),
                                                                          back_buffer.GetHeight());
        if (!depth)
        {
            LogError(std::format("深度を作れない: {}", DescribeHresult(depth.error())));
            return 1;
        }
        scene_view->renderer = std::move(*renderer);
        scene_view->depth = std::move(*depth);
        return std::nullopt;
    }

    std::optional<int32_t> RuntimeApp::ExecuteSceneGraph(RenderHardwareInterface::CommandList& commands,
                                                         RenderHardwareInterface::Texture& back_buffer)
    {
        // D-RND-01 のパス（Depth Prepass、GBuffer、Deferred Lighting、仮の出力）を、Render Graph で実行する。
        const auto& render_scene = GetRenderExtractContext().scene;
        RenderGraph::RenderGraph& scene_graph = scene_view->graph;
        scene_graph.Reset();
        const auto output_handle = scene_graph.ImportTexture(
            "Back Buffer", {.width = back_buffer.GetWidth(),
                            .height = back_buffer.GetHeight(),
                            .format = back_buffer.GetFormat(),
                            .initial_state = RenderHardwareInterface::ResourceState::RenderTarget,
                            .final_state = RenderHardwareInterface::ResourceState::RenderTarget});
        scene_graph.SetImportedTexture(output_handle, back_buffer);
        RenderPipeline::RenderView render_view = RenderPipeline::MakeRenderView(
            render_scene, back_buffer.GetWidth(), back_buffer.GetHeight(), scene_view->depth.get());
        // 描画モードとデバッグ表示（FR-SV-08）。エディタにつないでいないときは、Shaded と None。
        if (camera_service)
        {
            const auto& settings = camera_service->GetDebugViewSettings();
            render_view.draw_mode = settings.GetDrawMode(EditorLink::SCENE_VIEW_ID);
            render_view.debug_view_mode = settings.GetDebugViewMode(EditorLink::SCENE_VIEW_ID);
        }
        scene_view->deferred->Render(scene_graph, render_scene, render_view, scene_view->library.GetGpuModels(),
                                     *scene_view->materials, output_handle);
        scene_graph.Compile();
        scene_view->graph_markers.ClearRecords();
        if (const auto executed =
                scene_graph.Execute(*scene_view->graph_pool, commands, scene_view->graph_markers, *gpu_timer);
            !executed)
        {
            LogError(std::format("シーンを描けない: {}", DescribeHresult(executed.error())));
            return 1;
        }
        return std::nullopt;
    }

    void RuntimeApp::DrawEditorOverlay(RenderHardwareInterface::Texture& back_buffer,
                                       const EditorLink::ViewOptions& view_options)
    {
        if (!scene_view->overlay)
        {
            auto created = RenderPipeline::EditorOverlay::Create(*device, *heap, *frames, scene_view->textures,
                                                                 back_buffer.GetFormat());
            if (created)
            {
                scene_view->overlay = std::move(*created);
            }
            else
            {
                scene_view->overlay_failed = true;
                LogError(std::format("エディタ用の表示を作れない（出さない）: {}", DescribeHresult(created.error())));
            }
        }
        if (!scene_view->overlay)
        {
            return;
        }
        const auto& render_scene = GetRenderExtractContext().scene;
        // Gizmos メニューの Grid、Icons、Volume（FR-SV-06、FR-SV-07）。オフなら描かない。
        const RenderPipeline::EditorOverlayOptions overlay_options{.draw_grid = view_options.show_grid,
                                                                   .draw_icons = view_options.show_icons,
                                                                   .draw_volumes = view_options.show_volume,
                                                                   .stats = &frame_stats,
                                                                   .imgui_client = gizmo ? &*gizmo : nullptr};
        scene_view->overlay->RenderOverlay(render_scene, scene_view->library.GetGpuModels(), *scene_view->renderer,
                                           back_buffer, *scene_view->depth, overlay_options);
        scene_view->overlay->RenderImGui(render_scene, back_buffer, overlay_options);
    }

    void RuntimeApp::RecordCapture(RenderHardwareInterface::CommandList& commands,
                                   RenderHardwareInterface::Texture& back_buffer)
    {
        // CaptureFrame の依頼があれば、描き終えた絵を読み戻しのバッファに写す（editorOverlay が false
        // なら、エディタ用の表示は描いていない）。
        if (!frame_capture || !frame_capture->HasPending())
        {
            return;
        }
        if (!capture_readback || capture_readback->GetWidth() != back_buffer.GetWidth() ||
            capture_readback->GetHeight() != back_buffer.GetHeight())
        {
            capture_readback.reset();
            if (auto created = RenderHardwareInterface::ReadbackBuffer::Create(*device, back_buffer))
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
} // namespace SDEngine::App

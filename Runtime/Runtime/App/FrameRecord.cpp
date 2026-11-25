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
#include "Runtime/App/FrameLoop.h"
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
            auto materials =
                RenderPipeline::MaterialCache::Create(render.scene_view->textures, scene.asset_registry,
                                                      scene.project_directory.value_or(std::filesystem::path()));
            auto graph_pool = RenderGraph::TransientResourcePool::Create(*graphics.device, *graphics.heap);
            if (!materials || !graph_pool)
            {
                LogError("マテリアルの表かグラフのプールを作れない");
                return 1;
            }
            render.scene_view->deferred = std::move(*deferred);
            render.scene_view->materials = std::move(*materials);
            // 描画が始まる前に届いた Material の編集を、順番どおりに流す。
            for (const PendingMaterialEdit& edit : render.pending_material_edits)
            {
                render.ApplyMaterialEdit(edit);
            }
            render.pending_material_edits.clear();
            render.scene_view->graph_pool = std::move(*graph_pool);

            auto renderer =
                RenderPipeline::EditorMeshRenderer::Create(*graphics.device, *graphics.heap, *graphics.frames);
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

        std::optional<int32_t> ExecuteSceneGraph(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                                                 RenderHardwareInterface::Texture& back_buffer)
        {
            SceneRender& render = context.render;
            // D-RND-01 のパス（Depth Prepass、GBuffer、Deferred Lighting、仮の出力）を、Render Graph で実行する。
            const auto& render_scene = GetRenderExtractContext().scene;
            RenderGraph::RenderGraph& scene_graph = render.scene_view->graph;
            // Reflection Probe は、変わったときだけ、メインの描画の前に 6 面を撮る（FR-RND-05）。
            if (const auto captured = render.scene_view->deferred->CaptureReflectionProbes(
                    commands, render_scene, render.scene_view->library.GetGpuModels(), *render.scene_view->materials);
                !captured)
            {
                LogError(std::format("Reflection Probe を撮れない: {}", DescribeHresult(captured.error())));
                return 1;
            }
            scene_graph.Reset();
            const auto output_handle = scene_graph.ImportTexture(
                "Back Buffer", {.width = back_buffer.GetWidth(),
                                .height = back_buffer.GetHeight(),
                                .format = back_buffer.GetFormat(),
                                .initial_state = RenderHardwareInterface::ResourceState::RenderTarget,
                                .final_state = RenderHardwareInterface::ResourceState::RenderTarget});
            scene_graph.SetImportedTexture(output_handle, back_buffer);
            RenderPipeline::RenderView render_view = RenderPipeline::MakeRenderView(
                render_scene, back_buffer.GetWidth(), back_buffer.GetHeight(), render.scene_view->depth.get());
            // 描画モードとデバッグ表示（FR-SV-08）。エディタにつないでいないときは、Shaded と None。
            if (context.view_tools.camera_service)
            {
                const auto& settings = context.view_tools.camera_service->GetDebugViewSettings();
                render_view.draw_mode = settings.GetDrawMode(EditorLink::SCENE_VIEW_ID);
                render_view.debug_view_mode = settings.GetDebugViewMode(EditorLink::SCENE_VIEW_ID);
            }
            render.scene_view->deferred->Render(scene_graph, render_scene, render_view,
                                                render.scene_view->library.GetGpuModels(),
                                                *render.scene_view->materials, output_handle);
            scene_graph.Compile();
            render.scene_view->graph_markers.ClearRecords();
            if (const auto executed =
                    scene_graph.Execute(*render.scene_view->graph_pool, commands, render.scene_view->graph_markers,
                                        *context.graphics.gpu_timer);
                !executed)
            {
                LogError(std::format("シーンを描けない: {}", DescribeHresult(executed.error())));
                return 1;
            }
            return std::nullopt;
        }

        void DrawEditorOverlay(FrameContext& context, RenderHardwareInterface::Texture& back_buffer,
                               const EditorLink::ViewOptions& view_options)
        {
            GraphicsContext& graphics = context.graphics;
            SceneRender& render = context.render;
            if (!render.scene_view->overlay)
            {
                auto created =
                    RenderPipeline::EditorOverlay::Create(*graphics.device, *graphics.heap, *graphics.frames,
                                                          render.scene_view->textures, back_buffer.GetFormat());
                if (created)
                {
                    render.scene_view->overlay = std::move(*created);
                }
                else
                {
                    render.scene_view->overlay_failed = true;
                    LogError(
                        std::format("エディタ用の表示を作れない（出さない）: {}", DescribeHresult(created.error())));
                }
            }
            if (!render.scene_view->overlay)
            {
                return;
            }
            const auto& render_scene = GetRenderExtractContext().scene;
            // Gizmos メニューの Grid、Icons、Volume（FR-SV-06、FR-SV-07）。オフなら描かない。
            const RenderPipeline::EditorOverlayOptions overlay_options{
                .draw_grid = view_options.show_grid,
                .draw_icons = view_options.show_icons,
                .draw_volumes = view_options.show_volume,
                .stats = &context.debug.frame_stats,
                .imgui_client = context.view_tools.gizmo ? &*context.view_tools.gizmo : nullptr};
            render.scene_view->overlay->RenderOverlay(render_scene, render.scene_view->library.GetGpuModels(),
                                                      *render.scene_view->renderer, back_buffer,
                                                      *render.scene_view->depth, overlay_options);
            render.scene_view->overlay->RenderImGui(render_scene, back_buffer, overlay_options);
        }

        std::optional<int32_t> DrawSceneView(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                                             RenderHardwareInterface::Texture& back_buffer)
        {
            GraphicsContext& graphics = context.graphics;
            SceneViewTools& view_tools = context.view_tools;
            SceneRender& render = context.render;
            DebugTools& debug = context.debug;
            if (!render.scene_view->renderer)
            {
                if (const auto code = CreateSceneRenderer(context, back_buffer))
                {
                    return code;
                }
            }
            if (!EnsureDepthSize(*graphics.device, *graphics.frames, render.scene_view->depth, back_buffer))
            {
                return 1;
            }
            render.scene_view->textures.Collect();
            render.scene_view->uploader.Collect();
            // 載せられなかったモデルは ModelLibrary がログに書き、そのモデルの項目は描かない。
            if (!render.scene_view->library.UploadPending(render.scene_view->uploader))
            {
                LogWarning("GPU に載せられなかったモデルがある（そのモデルは描かない）");
            }
            if (const auto code = ExecuteSceneGraph(context, commands, back_buffer))
            {
                return code;
            }
            // Gizmos メニューの値（FR-SV-06）。エディタにつないでいないときは、すべてオン。
            const EditorLink::ViewOptions view_options =
                view_tools.camera_service ? view_tools.camera_service->GetViewOptions() : EditorLink::ViewOptions{};
            const auto& extract = GetRenderExtractContext().scene;
            // クリック選択の ID バッファ（FR-SV-04）。Editor Overlay より前。頼みがあるフレームだけ描く。
            if (view_tools.picking)
            {
                RenderPicking(*view_tools.picking, *render.scene_view, *graphics.device, *graphics.heap,
                              *graphics.frames, extract, context.scene.scene_holder.Get().GetId(), back_buffer,
                              view_tools.camera_service ? view_tools.camera_service->GetCamera().GetDistance() : 10.0f,
                              view_options.show_icons);
            }
            // エディタのビューには、グリッド、選択アウトライン、アイコン、Stats を足す（FR-SV-02）。
            // CaptureFrame の editorOverlay が false のフレームは、足さずに書く（D-EDT-16。FR-EDT-15
            // の再起動の前後の画像は、フレームごとに変わる Stats を含めずに比べる）。
            const bool capture_without_overlay = debug.frame_capture && debug.frame_capture->HasPending() &&
                                                 !debug.frame_capture->GetPending().editor_overlay;
            if (context.connection.editor != nullptr && !render.scene_view->overlay_failed && !capture_without_overlay)
            {
                DrawEditorOverlay(context, back_buffer, view_options);
            }
            return std::nullopt;
        }

        void RecordCapture(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                           RenderHardwareInterface::Texture& back_buffer)
        {
            DebugTools& debug = context.debug;
            // CaptureFrame の依頼があれば、描き終えた絵を読み戻しのバッファに写す（editorOverlay が false
            // なら、エディタ用の表示は描いていない）。
            if (!debug.frame_capture || !debug.frame_capture->HasPending())
            {
                return;
            }
            if (!debug.capture_readback || debug.capture_readback->GetWidth() != back_buffer.GetWidth() ||
                debug.capture_readback->GetHeight() != back_buffer.GetHeight())
            {
                debug.capture_readback.reset();
                if (auto created =
                        RenderHardwareInterface::ReadbackBuffer::Create(*context.graphics.device, back_buffer))
                {
                    debug.capture_readback = std::move(*created);
                }
            }
            if (debug.capture_readback)
            {
                commands.CopyTextureToReadback(back_buffer, *debug.capture_readback);
                context.capture_in_flight = true;
            }
            else
            {
                debug.frame_capture->Fail("読み戻しのバッファを作れない");
            }
        }
    } // namespace
        // Game View（FR-GV-01）。メインカメラだけで描く。子ウィンドウの大きさは、エディタが Aspect と Res から決める
        // （固定の Res は、子ウィンドウをその大きさの枠にして中央に置く）ので、ここでは描き先いっぱいに描く。
        std::optional<int32_t> DrawGameView(FrameContext& context, RenderHardwareInterface::CommandList& commands)
        {
            GraphicsContext& graphics = context.graphics;
            SceneViewTools& view_tools = context.view_tools;
            SceneRender& render = context.render;
            SceneView& view = *render.scene_view;
            RenderHardwareInterface::Texture& target = view_tools.game_surface->GetActiveSwapChain().GetCurrentBackBuffer();
            commands.ClearRenderTarget(target, SCENE_CLEAR_COLOR);
            auto& render_scene = GetRenderExtractContext().scene;
            const bool has_camera = view_tools.game_camera && view_tools.game_camera->is_main;
            if (has_camera)
            {
                if (!view.game_view_state)
                {
                    auto created = view.deferred->CreateViewRenderState();
                    if (!created)
                    {
                        LogError(std::format("Game View の状態を作れない: {}", DescribeHresult(created.error())));
                        return 1;
                    }
                    view.game_view_state = std::move(*created);
                }
                if (!EnsureDepthSize(*graphics.device, *graphics.frames, view.game_depth, target))
                {
                    return 1;
                }
                // Scene View のカメラに差し替わっているので、描く間だけメインカメラに戻す。
                const auto saved_camera = render_scene.camera;
                render_scene.camera = view_tools.game_camera;
                view.game_graph.Reset();
                const auto output_handle = view.game_graph.ImportTexture(
                    "Game Back Buffer", {.width = target.GetWidth(),
                                         .height = target.GetHeight(),
                                         .format = target.GetFormat(),
                                         .initial_state = RenderHardwareInterface::ResourceState::RenderTarget,
                                         .final_state = RenderHardwareInterface::ResourceState::RenderTarget});
                view.game_graph.SetImportedTexture(output_handle, target);
                const RenderPipeline::RenderView render_view = RenderPipeline::MakeRenderView(
                    render_scene, target.GetWidth(), target.GetHeight(), view.game_depth.get());
                view.deferred->Render(view.game_graph, render_scene, render_view, view.library.GetGpuModels(),
                                      *view.materials, output_handle, nullptr, view.game_view_state.get());
                view.game_graph.Compile();
                view.game_graph_markers.ClearRecords();
                const auto executed = view.game_graph.Execute(*view.graph_pool, commands, view.game_graph_markers,
                                                              *graphics.gpu_timer);
                render_scene.camera = saved_camera;
                if (!executed)
                {
                    LogError(std::format("Game View を描けない: {}", DescribeHresult(executed.error())));
                    return 1;
                }
            }
            if (view.overlay)
            {
                const bool show_stats =
                    view_tools.camera_service && view_tools.camera_service->GetGameViewOptions().show_stats;
                const RenderPipeline::EditorOverlayOptions options{.draw_grid = false,
                                                                   .draw_icons = false,
                                                                   .draw_selection_outline = false,
                                                                   .draw_volumes = false,
                                                                   .stats = show_stats ? &context.debug.frame_stats
                                                                                       : nullptr,
                                                                   .imgui_client = nullptr,
                                                                   .draw_no_camera = !has_camera};
                view.overlay->RenderImGui(render_scene, target, options);
            }
            commands.Transition(target, RESOURCE_STATE_PRESENT);
            view_tools.game_drawn = true;
            return std::nullopt;
        }


    std::optional<int32_t> RecordFrame(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                                       RenderHardwareInterface::Texture& back_buffer)
    {
        GraphicsContext& graphics = context.graphics;
        SceneViewTools& view_tools = context.view_tools;
        SceneRender& render = context.render;
        DebugTools& debug = context.debug;
        if (const auto begun = graphics.gpu_timer->BeginFrame(commands); !begun)
        {
            LogError(std::format("GPU のタイムスタンプを読めない: {}", DescribeHresult(begun.error())));
            return 1;
        }
        graphics.asset_textures->Collect();
        if (view_tools.picking && render.scene_view)
        {
            PollPicking(*view_tools.picking, *render.scene_view);
        }
        if (graphics.texture_reloader)
        {
            for (const Asset::ReloadedTexture& texture : graphics.texture_reloader->Update())
            {
                if (const auto replaced = graphics.guid_textures->Replace(texture.guid, texture.image); !replaced)
                {
                    LogError(
                        std::format("{} を GPU に載せられない: {}", texture.path, DescribeHresult(replaced.error())));
                    continue;
                }
                LogInfo(std::format("テクスチャを読み直した: {}", texture.path));
                context.reloaded_guids.push_back(texture.guid.ToString());
            }
        }

        // ECS のシーンを描くフレームか（メッシュとカメラが取り出されている）。
        const auto& extract = GetRenderExtractContext().scene;
        const bool draws_scene = !render.gltf_mode && render.scene_view && !extract.meshes.empty() && extract.camera;
        commands.ClearRenderTarget(back_buffer, draws_scene ? SCENE_CLEAR_COLOR : CLEAR_COLOR);
        // エディタのビューは、メッシュが 0 件でも描く（グリッド、アイコン、クリック選択の ID バッファのため。
        // ライトだけのシーンでも、アイコンを選べ、背景のクリックで選択を解除できる。FR-SV-04）。
        if (!render.gltf_mode && render.scene_view && extract.camera &&
            (!extract.meshes.empty() || context.connection.editor != nullptr))
        {
            if (const auto code = DrawSceneView(context, commands, back_buffer))
            {
                return code;
            }
        }
        else
        {
            commands.SetDescriptorHeaps(*graphics.heap);
            commands.SetPipeline(*graphics.root, graphics.pipeline_cache->Get(graphics.pipeline), back_buffer);
            commands.SetRootConstants(VERTICES);
            commands.SetViewportAndScissor(back_buffer.GetWidth(), back_buffer.GetHeight());
            commands.Draw(3);
        }
        if (view_tools.game_host && view_tools.game_surface->IsAttached() && render.scene_view &&
            render.scene_view->deferred)
        {
            if (const auto code = DrawGameView(context, commands))
            {
                return code;
            }
        }
        RecordCapture(context, commands, back_buffer);
        // 遅れの測定: 描き終えた絵の中央の画素を読み戻しに写す（GPU の完了は待たない）。
        if (debug.latency)
        {
            debug.latency->RecordCopy(*graphics.device, *graphics.frames, commands, back_buffer, context.frame);
        }
        // 描くシーンが無くて、ID バッファを描けなかった頼みは、何も選べないものとして返す（応答を待たせない）。
        if (view_tools.picking && view_tools.picking->HasPending())
        {
            CancelPendingPicks(*view_tools.picking);
        }
        commands.Transition(back_buffer, RESOURCE_STATE_PRESENT);
        graphics.gpu_timer->EndFrame(commands);
        return std::nullopt;
    }
} // namespace SDEngine::App

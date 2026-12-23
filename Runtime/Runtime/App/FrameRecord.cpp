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
#include "Runtime/App/FrameContent.h"
#include "Runtime/App/FrameLoop.h"
#include "Runtime/App/FrameSetup.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/RenderExtractSystem.h"

namespace SDEngine::App
{
    namespace
    {
        constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
        // ECS のシーンを描くときの背景。ヘッドレスのテストシーン（TestScenes/TestSceneCommon.h の
        // DEFAULT_CLEAR_COLOR）と同じにする （接続して描いた絵と、単体で描いた絵を比べる）。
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
            // Volume のデバッグパネルと同じ出所の Default Profile を、Volume のブレンドに渡す（D-PH-63）。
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
            // 描画のパス（Depth Prepass、GBuffer、Deferred Lighting、仮の出力）を、Render Graph で実行する。
            const auto& render_scene = GetRenderExtractContext().scene;
            RenderGraph::RenderGraph& scene_graph = render.scene_view->graph;
            // Reflection Probe は、変わったときだけ、メインの描画の前に 6 面を撮る。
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
            render_view.temporal_history = &render.scene_view->main_history;
            render_view.overlay_exposure_histogram = true; // Scene View だけ。Game View には重ねない
            // 描画モードとデバッグ表示。エディタにつないでいないときは、Shaded と None。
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
            // 作り直しで捨てる一時リソースと SRV の番号を、このフレームの完了まで残す。
            render.scene_view->graph_pool->SetLastUseFenceValue(context.graphics.frames->GetFrameFenceValue());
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
            const RenderPipeline::EditorOverlayOptions overlay_options =
                EditorLink::MakeSceneOverlayOptions(view_options, context.debug.frame_stats,
                                                    context.view_tools.gizmo ? &*context.view_tools.gizmo : nullptr);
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
            render.scene_view->graph_pool->Collect(graphics.frames->GetCompletedFenceValue());
            render.scene_view->game_graph_pool->Collect(graphics.frames->GetCompletedFenceValue());
            // 載せられなかったモデルは ModelLibrary がログに書き、そのモデルの項目は描かない。
            if (!render.scene_view->library.UploadPending(render.scene_view->uploader))
            {
                LogWarning("GPU に載せられなかったモデルがある（そのモデルは描かない）");
            }
            if (const auto code = ExecuteSceneGraph(context, commands, back_buffer))
            {
                return code;
            }
            // Gizmos メニューの値。エディタにつないでいないときは、すべてオン。
            const EditorLink::ViewOptions view_options =
                view_tools.camera_service ? view_tools.camera_service->GetViewOptions() : EditorLink::ViewOptions{};
            const auto& extract = GetRenderExtractContext().scene;
            // クリック選択の ID バッファ。Editor Overlay より前。頼みがあるフレームだけ描く。
            if (view_tools.picking)
            {
                RenderPicking(*view_tools.picking, *render.scene_view, *graphics.device, *graphics.heap,
                              *graphics.frames, extract, context.scene.scene_holder.Get().GetId(), back_buffer,
                              view_tools.camera_service ? view_tools.camera_service->GetCamera().GetDistance() : 10.0f,
                              view_options.show_icons);
            }
            // エディタのビューには、グリッド、選択アウトライン、アイコン、Stats を足す。
            // CaptureFrame の editorOverlay が false
            // のフレームは、足さずに書く（エディタの再起動の前後の画像は、フレームごとに変わる Stats
            // を含めずに比べる）。
            const bool capture_without_overlay =
                debug.frame_capture && debug.frame_capture->HasPending() &&
                debug.frame_capture->GetPending().view_id == EditorLink::SCENE_VIEW_ID &&
                !debug.frame_capture->GetPending().editor_overlay;
            if (context.connection.editor != nullptr && !render.scene_view->overlay_failed && !capture_without_overlay)
            {
                DrawEditorOverlay(context, back_buffer, view_options);
            }
            return std::nullopt;
        }
    } // namespace

    void RecordCapture(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                       RenderHardwareInterface::Texture& back_buffer, int32_t view_id)
    {
        DebugTools& debug = context.debug;
        // CaptureFrame の依頼があれば、描き終えた絵を読み戻しのバッファに写す（editorOverlay が false
        // なら、エディタ用の表示は描いていない）。
        if (!debug.frame_capture || !debug.frame_capture->HasPending() ||
            debug.frame_capture->GetPending().view_id != view_id)
        {
            return;
        }
        if (!debug.capture_readback || debug.capture_readback->GetWidth() != back_buffer.GetWidth() ||
            debug.capture_readback->GetHeight() != back_buffer.GetHeight())
        {
            debug.capture_readback.reset();
            if (auto created = RenderHardwareInterface::ReadbackBuffer::Create(*context.graphics.device, back_buffer))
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
        const bool can_draw_scene = !render.gltf_mode && render.scene_view;
        const bool draws_scene = can_draw_scene && !extract.meshes.empty() && extract.camera;
        const FrameContent content = ChooseFrameContent({.is_player = context.is_player,
                                                         .has_editor = context.connection.editor != nullptr,
                                                         .can_draw_scene = can_draw_scene,
                                                         .has_camera = static_cast<bool>(extract.camera),
                                                         .has_meshes = !extract.meshes.empty()});
        // プレイヤーの背景は、Game View と同じ色にそろえる。
        commands.ClearRenderTarget(back_buffer, context.is_player || draws_scene ? SCENE_CLEAR_COLOR : CLEAR_COLOR);
        // エディタのビューは、メッシュが 0 件でも描く（グリッド、アイコン、クリック選択の ID バッファのため。
        // ライトだけのシーンでも、アイコンを選べ、背景のクリックで選択を解除できる）。
        if (content == FrameContent::Scene)
        {
            if (const auto code = DrawSceneView(context, commands, back_buffer))
            {
                return code;
            }
        }
        else if (content == FrameContent::Black)
        {
            // 黒い窓になる理由を、ログで分かるようにする。
            if (!context.missing_camera_logged)
            {
                LogWarning("プレイヤー: 描くカメラが無い");
                context.missing_camera_logged = true;
            }
        }
        // shortcut: 三角形の PSO は SDR の形式だけなので、HDR の出力ではクリアだけにする,
        // HDR の単独ウィンドウで三角形を出すときに、その形式の PSO を作る。
        else if (back_buffer.GetFormat() == RenderHardwareInterface::SwapChain::FORMAT)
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
        else if (debug.frame_capture && debug.frame_capture->HasPending() &&
                 debug.frame_capture->GetPending().view_id == EditorLink::GAME_VIEW_ID)
        {
            // 描かないビューの依頼は、待たせずに断る。
            debug.frame_capture->Fail("Game View が付いていない");
        }
        RecordCapture(context, commands, back_buffer, EditorLink::SCENE_VIEW_ID);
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

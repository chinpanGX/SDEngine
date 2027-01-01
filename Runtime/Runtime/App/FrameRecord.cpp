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
#include "Runtime/App/ScenePreloadRecord.h"
#include "Runtime/App/SceneSwitchHistory.h"
#include "Runtime/App/SceneViewTools.h"
#include "RenderPipeline/UI/UiRenderer.h"
#include "Runtime/App/UiRecord.h"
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
            render_view.particle_materials = render.scene_view->particle_materials.get();
            render_view.overlay_exposure_histogram = true; // Scene View だけ。Game View には重ねない
            // エディタにつないだ窓は Scene View なので、ゲームの UI を画面に重ねず、板として 3D 空間に出す。
            Matrix4x4 ui_board;
            if (context.connection.editor == nullptr)
            {
                render_view.ui = &GetRenderExtractContext().ui;
                render_view.draw_world_ui = ShouldDrawWorldUi(render_scene.camera, false);
            }
            else if (render_scene.camera)
            {
                ui_board = RenderPipeline::MakeUiBoardMatrix(render_scene.camera->camera, back_buffer.GetWidth(),
                                                             back_buffer.GetHeight(), context.ui_screen_size.height);
                render_view.ui = &GetRenderExtractContext().ui;
                render_view.ui_pixel_to_clip = &ui_board;
            }
            // 描画モードとデバッグ表示。エディタにつないでいないときは、Shaded と None。
            if (context.view_tools.camera_service)
            {
                const auto& settings = context.view_tools.camera_service->GetDebugViewSettings();
                render_view.draw_mode = settings.GetDrawMode(EditorLink::SCENE_VIEW_ID);
                render_view.debug_view_mode = settings.GetDebugViewMode(EditorLink::SCENE_VIEW_ID);
            }
            // Scene View は、World Space の UI を実際の位置に描く。編集のため、Main Camera が無くても描く。
            // 半透明のパスは Shaded でなくても動くことがあるので、パスの有無に任せずに、ここで決める。
            if (context.connection.editor != nullptr && render_scene.camera)
            {
                render_view.draw_world_ui = IsSceneUiShown(render_view.draw_mode, render_view.debug_view_mode);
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
                // UI を描かない表示では、UI を選ばせない。後ろに見えているメッシュが選べる。
                const RenderPipeline::UiDrawList* pick_ui = nullptr;
                if (view_tools.camera_service)
                {
                    const auto& settings = view_tools.camera_service->GetDebugViewSettings();
                    if (IsSceneUiShown(settings.GetDrawMode(EditorLink::SCENE_VIEW_ID),
                                       settings.GetDebugViewMode(EditorLink::SCENE_VIEW_ID)))
                    {
                        pick_ui = &GetRenderExtractContext().ui;
                    }
                }
                RenderPicking(*view_tools.picking, *render.scene_view, *graphics.device, *graphics.heap,
                              *graphics.frames, extract, context.scene.scene_holder.Get().GetId(), back_buffer,
                              view_tools.camera_service ? view_tools.camera_service->GetCamera().GetDistance() : 10.0f,
                              view_options.show_icons, pick_ui);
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
        // 前のシーンの履歴を、このフレームのどの描画（Reflection Probe の撮影を含む）にも使わせない。
        if (render.scene_view &&
            DiscardHistoryAfterSwitch(*render.scene_view, context.scene.scene_manager.GetSwitchCount(),
                                      context.seen_switch_count))
        {
            LogInfo(std::format("シーンを切り替えたので、描画の履歴を捨てた: {}",
                                context.scene.scene_manager.GetActiveScene().path));
        }
        if (const auto code = UpdateScenePreload(context, back_buffer))
        {
            return code;
        }
        if (view_tools.picking && render.scene_view)
        {
            PollPicking(*view_tools.picking, *render.scene_view);
        }
        if (graphics.texture_reloader)
        {
            for (const Asset::ReloadedTexture& texture : graphics.texture_reloader->Update())
            {
                // GPU の差し替えが失敗しても、ファイルは変わっている。次のフレームの配置で、大きさを読み直す。
                if (context.scene.ui_content)
                {
                    context.scene.ui_content->ForgetImage(texture.guid);
                }
                if (const auto replaced = graphics.guid_textures->Replace(texture.guid, texture.image); !replaced)
                {
                    LogError(
                        std::format("{} を GPU に載せられない: {}", texture.path, DescribeHresult(replaced.error())));
                    continue;
                }
                LogInfo(std::format("テクスチャを読み直した: {}", texture.path));
                context.reloaded_guids.push_back(texture.guid.ToString());
            }
            // 差し替わったフォントは、次のフレームの抽出から使う。
            if (context.scene.font_library)
            {
                context.scene.font_library->Update(graphics.texture_reloader->GetChangedFonts());
            }
            if (context.scene.animation_library)
            {
                context.scene.animation_library->Update(graphics.texture_reloader->GetChangedAnimatorControllers());
                context.scene.animation_library->UpdateMasks(graphics.texture_reloader->GetChangedAvatarMasks());
            }
            // 差し替わった音は、次に鳴らす声から使う。
            if (context.scene.audio_clip_library)
            {
                context.scene.audio_clip_library->Update(graphics.texture_reloader->GetChangedAudioClips());
            }
            if (context.scene.audio_mixer_library)
            {
                context.scene.audio_mixer_library->Update(graphics.texture_reloader->GetChangedAudioMixers());
            }
        }
        else if (context.scene.audio_clip_library)
        {
            // 見張りが無くても、ワーカーが読み終えた音を受け取る。
            context.scene.audio_clip_library->Update({});
        }

        // ECS のシーンを描くフレームか（メッシュとカメラが取り出されている）。
        const auto& extract = GetRenderExtractContext().scene;
        const bool can_draw_scene = !render.gltf_mode && render.scene_view;
        const bool draws_scene = can_draw_scene && !extract.meshes.empty() && extract.camera;
        const FrameContent content = ChooseFrameContent({.is_player = context.is_player,
                                                         .has_editor = context.connection.editor != nullptr,
                                                         .can_draw_scene = can_draw_scene,
                                                         .has_camera = static_cast<bool>(extract.camera),
                                                         .has_meshes = !extract.meshes.empty(),
                                                         .has_ui = HasUi()});
        // プレイヤーの背景は、Game View と同じ色にそろえる。
        commands.ClearRenderTarget(back_buffer, context.is_player || draws_scene ? SCENE_CLEAR_COLOR : CLEAR_COLOR);
        // 描画を作るのは、ここの 1 か所。最初のフレームでも、字の準備の前に作っておく。
        const bool draws_ui_only = content == FrameContent::Black && can_draw_scene && HasUi();
        if ((content == FrameContent::Scene || draws_ui_only) && !render.scene_view->renderer)
        {
            if (const auto code = CreateSceneRenderer(context, back_buffer))
            {
                return code;
            }
        }
        PrepareUiGlyphs(context);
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
            if (draws_ui_only)
            {
                if (const auto code = RecordUiOnly(context, commands, back_buffer))
                {
                    return code;
                }
            }
            // 黒い窓になる理由を、ログで分かるようにする。
            else if (!context.missing_camera_logged)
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

#include <array>
#include <format>

#include "Core/Log.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/GameViewLayout.h"
#include "RenderPipeline/ImGui/DebugOverlay.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/ViewRenderState.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/FrameLoop.h"
#include "Runtime/App/FrameSetup.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/RenderExtractSystem.h"

namespace SDEngine::App
{
    namespace
    {
        // Scene View の背景（FrameRecord.cpp の SCENE_CLEAR_COLOR）と同じにする。余白もこの色。
        constexpr std::array<float, 4> GAME_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
        // D3D12_RESOURCE_STATE_PRESENT。Runtime.exe では d3d12.h を読まないため（cpp-runtime.md）。
        constexpr uint32_t RESOURCE_STATE_PRESENT = 0;
    } // namespace

    std::optional<RenderPipeline::GameViewLayout> GetGameViewLayout(FrameContext& context)
    {
        SceneViewTools& view_tools = context.view_tools;
        // つながっていないときの GetActiveSwapChain は窓の SwapChain を返すので、先に見る。
        if (!view_tools.game_surface || !view_tools.game_surface->IsAttached())
        {
            return std::nullopt;
        }
        RenderPipeline::GameViewAspect aspect = RenderPipeline::GameViewAspect::Free;
        RenderPipeline::GameViewResolution resolution = RenderPipeline::GameViewResolution::Panel;
        if (view_tools.camera_service)
        {
            const auto& game_options = view_tools.camera_service->GetGameViewOptions();
            aspect = game_options.aspect;
            resolution = game_options.resolution;
        }
        RenderHardwareInterface::Texture& target = view_tools.game_surface->GetActiveSwapChain().GetCurrentBackBuffer();
        return RenderPipeline::ComputeGameViewLayout(target.GetWidth(), target.GetHeight(), aspect, resolution);
    }

    // Game View。メインカメラだけで描く。子ウィンドウはパネル全体で、描く大きさと、その中で絵を出す
    // 範囲は、Aspect と Res から ComputeGameViewLayout が決める（固定の Res は、その解像度で描き、Final が
    // 範囲に伸縮して書く。余白は黒）。
    std::optional<int32_t> DrawGameView(FrameContext& context, RenderHardwareInterface::CommandList& commands)
    {
        GraphicsContext& graphics = context.graphics;
        SceneViewTools& view_tools = context.view_tools;
        SceneRender& render = context.render;
        SceneView& view = *render.scene_view;
        RenderHardwareInterface::Texture& target = view_tools.game_surface->GetActiveSwapChain().GetCurrentBackBuffer();
        commands.ClearRenderTarget(target, GAME_CLEAR_COLOR);
        auto& render_scene = GetRenderExtractContext().scene;
        const bool show_stats = view_tools.camera_service && view_tools.camera_service->GetGameViewOptions().show_stats;
        const RenderPipeline::GameViewLayout layout =
            GetGameViewLayout(context).value_or(RenderPipeline::GameViewLayout{});
        const bool has_camera = view_tools.game_camera && view_tools.game_camera->is_main;
        // カメラが無くても、UI があれば黒の上に UI を描く。
        const RenderPipeline::UiDrawList& ui = GetRenderExtractContext().ui;
        const bool has_ui = !ui.IsEmpty();
        if ((has_camera || has_ui) && layout.render_width != 0 && layout.render_height != 0)
        {
            // 無いか、バックバッファの形式が変わったら（HDR Output）作る。Final の PSO が形式ごとのため。
            if (!view.game_view_state || view.game_view_format != target.GetFormat())
            {
                // 作り直すときは、GPU が使い終えてから放す。
                if (view.game_view_state)
                {
                    if (const auto idle = graphics.frames->WaitIdle(); !idle)
                    {
                        LogError(std::format("Game View の状態を放せない: {}", DescribeHresult(idle.error())));
                        return 1;
                    }
                }
                view.game_view_format = target.GetFormat();
                auto created = view.deferred->CreateViewRenderState(target.GetFormat());
                if (!created)
                {
                    LogError(std::format("Game View の状態を作れない: {}", DescribeHresult(created.error())));
                    return 1;
                }
                view.game_view_state = std::move(*created);
            }
            RenderPipeline::ViewRenderState& state = *view.game_view_state;
            // 深度は、描く大きさ（子ウィンドウの大きさとは限らない）で持つ。無いか、大きさが変わったら作る。
            // UI だけを描くときは使わないので、作らない。
            if (has_camera && (!view.game_depth || view.game_depth->GetWidth() != layout.render_width ||
                               view.game_depth->GetHeight() != layout.render_height))
            {
                // 作り直すときは、GPU が使い終えてから放す。
                if (view.game_depth)
                {
                    if (const auto idle = graphics.frames->WaitIdle(); !idle)
                    {
                        LogError(std::format("Game View の深度を放せない: {}", DescribeHresult(idle.error())));
                        return 1;
                    }
                }
                auto depth = RenderHardwareInterface::Texture::CreateDepthStencil(*graphics.device, layout.render_width,
                                                                                  layout.render_height);
                if (!depth)
                {
                    LogError(std::format("Game View の深度を作れない: {}", DescribeHresult(depth.error())));
                    return 1;
                }
                view.game_depth = std::move(*depth);
            }
            // Scene View のカメラに差し替わっているので、描く間だけメインカメラに戻す。
            const auto saved_camera = render_scene.camera;
            if (has_camera)
            {
                render_scene.camera = view_tools.game_camera;
            }
            view.game_graph.Reset();
            const auto output_handle = view.game_graph.ImportTexture(
                "Game Back Buffer", {.width = target.GetWidth(),
                                     .height = target.GetHeight(),
                                     .format = target.GetFormat(),
                                     .initial_state = RenderHardwareInterface::ResourceState::RenderTarget,
                                     .final_state = RenderHardwareInterface::ResourceState::RenderTarget});
            view.game_graph.SetImportedTexture(output_handle, target);
            RenderPipeline::RenderView render_view;
            if (has_camera)
            {
                render_view = RenderPipeline::MakeRenderView(render_scene, layout.render_width, layout.render_height,
                                                             view.game_depth.get());
            }
            else
            {
                render_view.width = layout.render_width;
                render_view.height = layout.render_height;
            }
            render_view.ui = &ui;
            // カメラが無いフレームにも同じ履歴を渡す（カメラが戻ったときに、古い履歴を使わせないため）。
            render_view.temporal_history = &view.game_history;
            state.volume_manager.SetDefaultProfile(
                context.scene.default_volume_profile ? &*context.scene.default_volume_profile : nullptr);
            if (has_camera)
            {
                // シーンの Volume を、メインカメラの位置と Volume Mask でブレンドする（Scene View
                // のカメラは使わない）。
                const auto& eye = render_view.camera->position;
                state.volume_manager.Update(state.volume_stack, render_scene.volumes, Vector3{eye.x, eye.y, eye.z},
                                            LayerMask{view_tools.game_camera->volume_mask});
            }
            else
            {
                // カメラが無ければ、シーンの Volume は使わない。基準白などは、既定の Profile の値になる。
                state.volume_manager.Update(state.volume_stack, {}, Vector3{}, LayerMask{});
            }
            if (state.post_state)
            {
                // Final が、描いた絵を子ウィンドウの中のこの範囲に書く。
                state.post_state->output_x = layout.viewport_x;
                state.post_state->output_y = layout.viewport_y;
                state.post_state->output_width = layout.viewport_width;
                state.post_state->output_height = layout.viewport_height;
            }
            if (has_camera)
            {
                view.deferred->Render(view.game_graph, render_scene, render_view, view.library.GetGpuModels(),
                                      *view.materials, output_handle, &state.volume_stack, &state);
            }
            else
            {
                view.deferred->RenderUiOnly(view.game_graph, render_view, *view.materials, output_handle,
                                            &state.volume_stack, &state);
            }
            view.game_graph.Compile();
            view.game_graph_markers.ClearRecords();
            // 作り直しで捨てる一時リソースと SRV の番号を、このフレームの完了まで残す。
            view.game_graph_pool->SetLastUseFenceValue(graphics.frames->GetFrameFenceValue());
            const auto executed =
                view.game_graph.Execute(*view.game_graph_pool, commands, view.game_graph_markers, *graphics.gpu_timer);
            render_scene.camera = saved_camera;
            if (!executed)
            {
                LogError(std::format("Game View を描けない: {}", DescribeHresult(executed.error())));
                return 1;
            }
        }
        // shortcut: オーバーレイの PSO は SDR の形式だけなので、HDR の出力では Stats と「カメラなし」を描かない,
        // HDR の Game View にも出すときは、EditorOverlay に出力の形式ごとの PSO を持たせる。
        RenderPipeline::DebugOverlay& debug_overlay = context.debug.debug_overlay;
        const bool sdr_target = target.GetFormat() == RenderHardwareInterface::SwapChain::FORMAT;
        if (debug_overlay.IsVisible() && sdr_target && !view.game_overlay && !view.game_overlay_failed)
        {
            auto created = RenderPipeline::EditorOverlay::Create(*graphics.device, *graphics.heap, *graphics.frames,
                                                                 view.textures, target.GetFormat());
            if (created)
            {
                view.game_overlay = std::move(*created);
            }
            else
            {
                view.game_overlay_failed = true;
                LogError(std::format("Game View のデバッグ表示を作れない（出さない）: {}",
                                     DescribeHresult(created.error())));
            }
        }
        if (debug_overlay.IsVisible() && sdr_target && view.game_overlay)
        {
            // 出しているあいだだけ、別のコンテキストで Stats と一緒に描く。隠すと下の元の描き方に戻る。
            const RenderPipeline::EditorOverlayOptions options{.draw_grid = false,
                                                               .draw_icons = false,
                                                               .draw_selection_outline = false,
                                                               .draw_volumes = false,
                                                               .stats =
                                                                   show_stats ? &context.debug.frame_stats : nullptr,
                                                               .imgui_client = &debug_overlay,
                                                               .draw_no_camera = !has_camera && !has_ui};
            view.game_overlay->RenderImGui(render_scene, target, options);
        }
        else if (view.overlay && sdr_target)
        {
            const RenderPipeline::EditorOverlayOptions options{.draw_grid = false,
                                                               .draw_icons = false,
                                                               .draw_selection_outline = false,
                                                               .draw_volumes = false,
                                                               .stats =
                                                                   show_stats ? &context.debug.frame_stats : nullptr,
                                                               .imgui_client = nullptr,
                                                               .draw_no_camera = !has_camera && !has_ui};
            view.overlay->RenderImGui(render_scene, target, options);
        }
        RecordCapture(context, commands, target, EditorLink::GAME_VIEW_ID);
        commands.Transition(target, RESOURCE_STATE_PRESENT);
        view_tools.game_drawn = true;
        return std::nullopt;
    }
} // namespace SDEngine::App

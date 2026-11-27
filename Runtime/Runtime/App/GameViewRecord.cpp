#include <array>
#include <format>

#include "Core/Log.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderPipeline/DeferredRenderer.h"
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
        // Scene View の背景（FrameRecord.cpp の SCENE_CLEAR_COLOR）と同じにする。
        constexpr std::array<float, 4> GAME_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
        // D3D12_RESOURCE_STATE_PRESENT。Runtime.exe では d3d12.h を読まないため（cpp-runtime.md）。
        constexpr uint32_t RESOURCE_STATE_PRESENT = 0;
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
        commands.ClearRenderTarget(target, GAME_CLEAR_COLOR);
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
            const auto executed =
                view.game_graph.Execute(*view.graph_pool, commands, view.game_graph_markers, *graphics.gpu_timer);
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
                                                               .stats =
                                                                   show_stats ? &context.debug.frame_stats : nullptr,
                                                               .imgui_client = nullptr,
                                                               .draw_no_camera = !has_camera};
            view.overlay->RenderImGui(render_scene, target, options);
        }
        commands.Transition(target, RESOURCE_STATE_PRESENT);
        view_tools.game_drawn = true;
        return std::nullopt;
    }
} // namespace SDEngine::App

#include "Runtime/App/UiRecord.h"

#include <format>

#include "Core/Log.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/RenderView.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/FrameContent.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/RenderExtractSystem.h"

namespace SDEngine::App
{
    void SendUiDrivenRects(FrameContext& context)
    {
        if (auto& sender = context.debug.ui_driven_rect_sender)
        {
            sender->Update(FrameClock::now(), context.scene.scene_holder.Get(), GetRenderExtractContext().selection);
        }
    }

    void UpdateUiScreenSize(FrameContext& context)
    {
        RenderHardwareInterface::SwapChain& swap_chain = context.ActiveSwapChain();
        const std::optional<RenderPipeline::GameViewLayout> game_view = GetGameViewLayout(context);
        context.ui_screen_size = ChooseUiScreenSize({
            .has_game_surface = context.view_tools.game_surface.has_value(),
            .game_view = game_view,
            .back_buffer = {swap_chain.GetWidth(), swap_chain.GetHeight()},
            .last = context.ui_screen_size,
        });
        Scene::Scene& scene = context.scene.scene_holder.Get();
        scene.SetUiScreenSize(context.ui_screen_size);
        // マウスの位置は窓の px で届くので、絵を出している範囲も渡す（余白と拡大があっても、同じ UI に当てるため）。
        scene.SetUiInputRect(ChooseUiInputRect(game_view));
    }

    bool HasUi()
    {
        return !GetRenderExtractContext().ui.IsEmpty();
    }

    void PrepareUiGlyphs(FrameContext& context)
    {
        SceneRender& render = context.render;
        if (!render.scene_view || !render.scene_view->deferred)
        {
            return;
        }
        const bool captures = context.debug.frame_capture && context.debug.frame_capture->HasRequest();
        // 失敗のログは、描画の側が 1 回だけ出す。
        (void)render.scene_view->deferred->PrepareUiGlyphs(
            GetRenderExtractContext().ui, captures ? RenderPipeline::GlyphWait::All : RenderPipeline::GlyphWait::None);
    }

    std::optional<int32_t> RecordUiOnly(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                                        RenderHardwareInterface::Texture& back_buffer)
    {
        GraphicsContext& graphics = context.graphics;
        SceneView& view = *context.render.scene_view;
        view.textures.Collect();
        view.uploader.Collect();
        view.graph_pool->Collect(graphics.frames->GetCompletedFenceValue());
        view.graph.Reset();
        const auto output_handle = view.graph.ImportTexture(
            "Back Buffer", {.width = back_buffer.GetWidth(),
                            .height = back_buffer.GetHeight(),
                            .format = back_buffer.GetFormat(),
                            .initial_state = RenderHardwareInterface::ResourceState::RenderTarget,
                            .final_state = RenderHardwareInterface::ResourceState::RenderTarget});
        view.graph.SetImportedTexture(output_handle, back_buffer);
        RenderPipeline::RenderView render_view;
        render_view.width = back_buffer.GetWidth();
        render_view.height = back_buffer.GetHeight();
        render_view.ui = &GetRenderExtractContext().ui;
        // カメラのあるフレームと同じ履歴を渡す（カメラが戻ったときに、古い履歴を使わせないため）。
        render_view.temporal_history = &view.main_history;
        view.deferred->RenderUiOnly(view.graph, render_view, *view.materials, output_handle);
        view.graph.Compile();
        view.graph_markers.ClearRecords();
        // 作り直しで捨てる一時リソースと SRV の番号を、このフレームの完了まで残す。
        view.graph_pool->SetLastUseFenceValue(graphics.frames->GetFrameFenceValue());
        if (const auto executed =
                view.graph.Execute(*view.graph_pool, commands, view.graph_markers, *graphics.gpu_timer);
            !executed)
        {
            LogError(std::format("UI を描けない: {}", DescribeHresult(executed.error())));
            return 1;
        }
        return std::nullopt;
    }
} // namespace SDEngine::App

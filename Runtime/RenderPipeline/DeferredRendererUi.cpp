#include "pch.h"

#include "RenderPipeline/DeferredRenderer.h"

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/FinalPass.h"
#include "RenderPipeline/PostProcess/PostProcessPass.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/PostProcess/UberPass.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/UI/UiRenderer.h"
#include "RenderPipeline/ViewRenderState.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    Result<void> DeferredRenderer::PrepareUiGlyphs(const UiDrawList& list, GlyphWait wait)
    {
        return this->ui_renderer->PrepareGlyphs(list, wait);
    }

    void DeferredRenderer::ClearUiGlyphs()
    {
        this->ui_renderer->ClearGlyphs();
    }

    void DeferredRenderer::RenderUiOnly(RenderGraph::RenderGraph& graph, const RenderView& view,
                                        MaterialCache& materials, RenderGraph::TextureHandle output,
                                        const VolumeStack* volume_stack, ViewRenderState* view_state)
    {
        this->active_post = view_state != nullptr ? view_state->post_state.get() : this->post_state.get();
        PostProcessViewState* s = this->active_post;
        // 前のグラフのハンドルを、読み戻しなどの呼ぶ側に返さない。
        s->final_input = {};
        this->data.scene_color = {};
        this->data.debug_view = {};
        this->data.targets = {};
        if (view.temporal_history != nullptr)
        {
            // このフレームは Scene Color を作らないので、カメラが戻ったフレームで古い履歴を混ぜない。
            view.temporal_history->valid = false;
        }
        const VolumeStack& stack = volume_stack != nullptr ? *volume_stack : *this->default_volume;
        s->width = view.IsUpscaling() ? view.output_width : view.width;
        s->height = view.IsUpscaling() ? view.output_height : view.height;
        // 前に同じ state でカメラのあるフレームを描いていても、Film Grain、ディザ、背景の塗りを残さない。
        // ディザはカメラの設定なので、カメラが無ければ掛けない。
        s->final_constants = {};
        FillOutputConstants(stack, s->final_constants);
        s->grain_index = 0;
        s->dither = false;
        s->fxaa = false;
        s->fill_background = false;

        graph.AddPass(
            "UI Clear",
            [s](RenderGraph::RenderGraphBuilder& builder) {
                s->ui_target =
                    builder.Create("UI Target", {.width = s->width, .height = s->height, .format = UBER_OUTPUT_FORMAT});
                builder.Write(s->ui_target);
            },
            [s](RenderGraph::RenderGraphContext& context) {
                // 作るときのクリア色と同じ色で塗る（違う色は Debug Layer が警告する）。
                context.GetCommandList().ClearRenderTarget(context.GetTexture(s->ui_target), {0.0f, 0.0f, 0.0f, 1.0f});
            });
        if (view.ui != nullptr)
        {
            this->ui_renderer->AddPass(graph, *view.ui, materials, s->ui_target, s->width, s->height,
                                       view.ui_pixel_to_clip);
        }
        AddUiOutputPass(graph, *s, s->ui_target, output);
    }
}

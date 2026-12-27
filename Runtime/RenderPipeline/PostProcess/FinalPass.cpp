#include "pch.h"

#include "RenderPipeline/PostProcess/FinalPass.h"

#include <array>
#include <cstring>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/PostProcess/UberPass.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/UI/UiDrawList.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // 出力の中の書く範囲（Game View）を、ビューポートと定数に入れる。
        void SetOutputViewport(Rhi::CommandList& commands, const PostProcessViewState& s, FinalConstants& constants)
        {
            if (s.output_width != 0 && s.output_height != 0)
            {
                // 描いた大きさ（width x height）を、出力の中の指定の範囲に伸縮して書く。
                commands.SetViewportAndScissorRect(s.output_x, s.output_y, s.output_width, s.output_height);
                constants.output_offset[0] = static_cast<float>(s.output_x);
                constants.output_offset[1] = static_cast<float>(s.output_y);
                constants.input_scale[0] = static_cast<float>(s.width) / static_cast<float>(s.output_width);
                constants.input_scale[1] = static_cast<float>(s.height) / static_cast<float>(s.output_height);
            }
            else
            {
                commands.SetViewportAndScissor(s.width, s.height);
            }
        }

        void SetConstants(Rhi::CommandList& commands, const FinalConstants& constants)
        {
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
            std::memcpy(values.data(), &constants, sizeof(constants));
            commands.SetRootConstants(std::span<const uint32_t>(values));
        }

        bool IsHdrOutput(OutputEncoding encoding) noexcept
        {
            return encoding == OutputEncoding::Pq || encoding == OutputEncoding::ScRgb;
        }
    }

    FinalPassFeatures SelectFinalPassFeatures(const RenderView& view)
    {
        // UI は、通常の表示だけに重ねる。デバッグ表示は出力を上書きし、Shaded Wireframe は線が UI の上に乗る。
        const bool ui = view.ui != nullptr && !view.ui->IsEmpty() && view.debug_view_mode == DebugViewMode::None &&
                        view.draw_mode == DrawMode::Shaded && !view.skip_exposure_and_post;
        return {.fxaa =
                    view.anti_aliasing == AntiAliasingMode::FastApproximateAntiAliasing && !view.skip_exposure_and_post,
                .ui = ui};
    }

    void AddFinalPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state, RenderGraph::TextureHandle output)
    {
        PostProcessViewState* s = &state;
        // FXAA のときは、Final は中間のテクスチャに等倍で書く（Film Grain、ディザ、背景まで。仕様の順）。
        const bool fxaa = s->fxaa;
        graph.AddPass(
            "Final",
            [output, s, fxaa](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->final_input);
                if (s->fill_background)
                {
                    // 背景の色を塗る画素（深度 0）を決めるために、深度を読む。
                    builder.Read(s->background_depth);
                }
                if (fxaa)
                {
                    s->fxaa_input = builder.Create(
                        "FXAA Input", {.width = s->width, .height = s->height, .format = UBER_OUTPUT_FORMAT});
                    builder.Write(s->fxaa_input);
                }
                else
                {
                    builder.Write(output);
                }
            },
            [output, s, fxaa](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                FinalConstants constants = s->final_constants;
                constants.output_encoding = static_cast<uint32_t>(s->output_encoding);
                constants.dither = s->dither ? 1u : 0u;
                if (fxaa)
                {
                    commands.SetPipeline(*s->root, *s->final_fxaa_input, context.GetTexture(s->fxaa_input));
                    commands.SetViewportAndScissor(s->width, s->height);
                    // SDR は線形のまま（ディザまで）。HDR は nit にする前で止め、ディザは FXAA のパスが掛ける。
                    const bool hdr = IsHdrOutput(s->output_encoding);
                    constants.output_encoding =
                        static_cast<uint32_t>(hdr ? OutputEncoding::LinearHdr : OutputEncoding::None);
                    constants.dither = !hdr && s->dither ? 1u : 0u;
                }
                else
                {
                    commands.SetPipeline(*s->root, *s->final_pass, context.GetTexture(output));
                    SetOutputViewport(commands, *s, constants);
                }
                constants.input_index = context.GetSrvIndex(s->final_input);
                constants.fill_background = s->fill_background ? 1u : 0u;
                if (s->fill_background)
                {
                    constants.background_depth_index = context.GetSrvIndex(s->background_depth);
                    std::memcpy(constants.background_color, s->background_color, sizeof(constants.background_color));
                }
                SetConstants(commands, constants);
                commands.Draw(3);
            });
        if (!fxaa)
        {
            return;
        }
        graph.AddPass(
            "FXAA",
            [output, s](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->fxaa_input);
                builder.Write(output);
            },
            [output, s](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->final_fxaa, context.GetTexture(output));
                FinalConstants constants = s->final_constants;
                SetOutputViewport(commands, *s, constants);
                constants.input_index = context.GetSrvIndex(s->fxaa_input);
                constants.output_encoding = static_cast<uint32_t>(s->output_encoding);
                // Film Grain と背景は Final で済んでいる。ディザは PQ の符号の値に足すものだけが残る。
                constants.dither = s->output_encoding == OutputEncoding::Pq && s->dither ? 1u : 0u;
                constants.grain_intensity = 0.0f;
                constants.fill_background = 0;
                SetConstants(commands, constants);
                commands.Draw(3);
            });
    }

    RenderGraph::TextureHandle AddFinalPassToUiTarget(RenderGraph::RenderGraph& graph, PostProcessViewState& state)
    {
        PostProcessViewState* s = &state;
        const bool fxaa = s->fxaa;
        const RenderGraph::TextureDesc intermediate = {
            .width = s->width, .height = s->height, .format = UBER_OUTPUT_FORMAT};
        // FXAA の前と同じ形で止める。SDR は線形のままディザまで、HDR は nit にする前まで。
        graph.AddPass(
            "Final",
            [s, fxaa, intermediate](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->final_input);
                if (s->fill_background)
                {
                    builder.Read(s->background_depth);
                }
                if (fxaa)
                {
                    s->fxaa_input = builder.Create("FXAA Input", intermediate);
                    builder.Write(s->fxaa_input);
                }
                else
                {
                    s->ui_target = builder.Create("UI Target", intermediate);
                    builder.Write(s->ui_target);
                }
            },
            [s, fxaa](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->final_fxaa_input,
                                     context.GetTexture(fxaa ? s->fxaa_input : s->ui_target));
                commands.SetViewportAndScissor(s->width, s->height);
                FinalConstants constants = s->final_constants;
                const bool hdr = IsHdrOutput(s->output_encoding);
                constants.output_encoding =
                    static_cast<uint32_t>(hdr ? OutputEncoding::LinearHdr : OutputEncoding::None);
                constants.dither = !hdr && s->dither ? 1u : 0u;
                constants.input_index = context.GetSrvIndex(s->final_input);
                constants.fill_background = s->fill_background ? 1u : 0u;
                if (s->fill_background)
                {
                    constants.background_depth_index = context.GetSrvIndex(s->background_depth);
                    std::memcpy(constants.background_color, s->background_color, sizeof(constants.background_color));
                }
                SetConstants(commands, constants);
                commands.Draw(3);
            });
        if (!fxaa)
        {
            return s->ui_target;
        }
        // UI に FXAA が掛からないように、FXAA は UI を重ねる前に済ませる。符号化は最後のパスに残す。
        graph.AddPass(
            "FXAA",
            [s, intermediate](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->fxaa_input);
                s->ui_target = builder.Create("UI Target", intermediate);
                builder.Write(s->ui_target);
            },
            [s](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->final_fxaa_ui_target, context.GetTexture(s->ui_target));
                commands.SetViewportAndScissor(s->width, s->height);
                FinalConstants constants = s->final_constants;
                constants.input_index = context.GetSrvIndex(s->fxaa_input);
                constants.output_encoding = static_cast<uint32_t>(
                    IsHdrOutput(s->output_encoding) ? OutputEncoding::LinearHdr : OutputEncoding::None);
                constants.dither = 0;
                constants.grain_intensity = 0.0f;
                constants.fill_background = 0;
                SetConstants(commands, constants);
                commands.Draw(3);
            });
        return s->ui_target;
    }

    void AddUiOutputPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state,
                         RenderGraph::TextureHandle ui_target, RenderGraph::TextureHandle output)
    {
        PostProcessViewState* s = &state;
        graph.AddPass(
            "UI Output",
            [ui_target, output](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(ui_target);
                builder.Write(output);
            },
            [ui_target, output, s](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->final_pass, context.GetTexture(output));
                FinalConstants constants = s->final_constants;
                SetOutputViewport(commands, *s, constants);
                constants.input_index = context.GetSrvIndex(ui_target);
                constants.output_encoding = static_cast<uint32_t>(s->output_encoding);
                // Film Grain、背景、SDR のディザは、UI を重ねる前に済んでいる。PQ の符号の値に足すディザだけが残る。
                constants.dither = s->output_encoding == OutputEncoding::Pq && s->dither ? 1u : 0u;
                constants.grain_intensity = 0.0f;
                constants.fill_background = 0;
                SetConstants(commands, constants);
                commands.Draw(3);
            });
    }
}

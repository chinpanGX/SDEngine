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

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddFinalPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state, RenderGraph::TextureHandle output)
    {
        PostProcessViewState* s = &state;
        graph.AddPass(
            "Final",
            [output, s](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->final_input);
                if (s->fill_background)
                {
                    // 背景の色を塗る画素（深度 0）を決めるために、深度を読む（D-EDT-39）。
                    builder.Read(s->background_depth);
                }
                builder.Write(output);
            },
            [output, s](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->final_pass, context.GetTexture(output));
                FinalConstants constants = s->final_constants;
                if (s->output_width != 0 && s->output_height != 0)
                {
                    // 描いた大きさ（width x height）を、出力の中の指定の範囲に伸縮して書く（FR-GV-01）。
                    commands.SetViewportAndScissorRect(s->output_x, s->output_y, s->output_width, s->output_height);
                    constants.output_offset[0] = static_cast<float>(s->output_x);
                    constants.output_offset[1] = static_cast<float>(s->output_y);
                    constants.input_scale[0] = static_cast<float>(s->width) / static_cast<float>(s->output_width);
                    constants.input_scale[1] = static_cast<float>(s->height) / static_cast<float>(s->output_height);
                }
                else
                {
                    commands.SetViewportAndScissor(s->width, s->height);
                }
                constants.input_index = context.GetSrvIndex(s->final_input);
                constants.output_encoding = static_cast<uint32_t>(s->output_encoding);
                constants.dither = s->dither ? 1u : 0u;
                constants.fill_background = s->fill_background ? 1u : 0u;
                if (s->fill_background)
                {
                    constants.background_depth_index = context.GetSrvIndex(s->background_depth);
                    std::memcpy(constants.background_color, s->background_color, sizeof(constants.background_color));
                }
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

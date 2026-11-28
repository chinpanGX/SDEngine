#include "pch.h"

#include "RenderPipeline/PostProcess/UberPass.h"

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

    void AddUberPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state,
                     RenderGraph::TextureHandle scene_color)
    {
        PostProcessViewState* s = &state;
        graph.AddPass(
            "Uber",
            [scene_color, s](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(scene_color);
                if (s->bloom_plan.levels > 0)
                {
                    builder.Read(s->bloom_result);
                }
                s->uber_output = builder.Create("Uber Output",
                                                {.width = s->width, .height = s->height, .format = UBER_OUTPUT_FORMAT});
                builder.Write(s->uber_output);
                s->final_input = s->uber_output;
            },
            [scene_color, s](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->uber, context.GetTexture(s->uber_output));
                commands.SetViewportAndScissor(s->width, s->height);
                UberConstants constants = s->uber_constants;
                constants.scene_color_index = context.GetSrvIndex(scene_color);
                constants.lut_index = s->lut->GetTexture().GetSrvIndex();
                constants.exposure_index = s->exposure_state->GetSrvIndex();
                if (s->bloom_plan.levels > 0)
                {
                    constants.bloom_index = context.GetSrvIndex(s->bloom_result);
                }
                ApplyDirtTexture(constants, s->dirt_index); // Dirt のテクスチャが引けなければ掛けない
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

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
                builder.Write(output);
            },
            [output, s](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                commands.SetPipeline(*s->root, *s->final_pass, context.GetTexture(output));
                commands.SetViewportAndScissor(s->width, s->height);
                FinalConstants constants = s->final_constants;
                constants.input_index = context.GetSrvIndex(s->final_input);
                constants.encode_srgb = s->encode_srgb ? 1u : 0u;
                constants.dither = s->dither ? 1u : 0u;
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

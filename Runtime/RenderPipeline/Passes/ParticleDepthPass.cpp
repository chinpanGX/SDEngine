#include "pch.h"

#include "RenderPipeline/Passes/ParticleDepthPass.h"

#include <array>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddParticleDepthPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data)
    {
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "ParticleDepth",
            [depth, pass_data](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(depth);
                pass_data->particle_depth = builder.Create(
                    "Particle Depth",
                    {.width = pass_data->width, .height = pass_data->height, .format = Rhi::Format::R32Float});
                builder.Write(pass_data->particle_depth);
            },
            [depth, pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetPipeline(*d.root, *d.particle_depth_copy, context.GetTexture(d.particle_depth));
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    context.GetTexture(depth).GetSrvIndex()};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

#include "pch.h"

#include "RenderPipeline/Passes/TonemapPass.h"

#include <array>
#include <bit>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddTonemapPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                        const DeferredPassData& data)
    {
        const DeferredPassData* pass_data = &data;
        const RenderGraph::TextureHandle scene_color = data.scene_color;
        graph.AddPass(
            "Tonemap",
            [scene_color, output](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(scene_color);
                builder.Write(output);
            },
            [scene_color, output, pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetPipeline(*d.root, *d.tonemap, context.GetTexture(output));
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    context.GetSrvIndex(scene_color), d.encode_srgb ? 1u : 0u, std::bit_cast<uint32_t>(d.exposure)};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

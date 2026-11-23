#include "pch.h"

#include "RenderPipeline/Passes/DepthPrepass.h"

#include <array>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddDepthPrepass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth,
                         const DeferredPassData& data)
    {
        const DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Depth Prepass",
            [depth](RenderGraph::RenderGraphBuilder& builder) {
                builder.Write(depth, RenderGraph::Access::DepthWrite);
            },
            [depth, pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& depth_texture = context.GetTexture(depth);
                commands.ClearDepthStencil(depth_texture);
                if (d.draws.empty())
                {
                    return;
                }
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetViewportAndScissor(d.width, d.height);
                const Rhi::GraphicsPipelineState* current = nullptr;
                for (const DeferredDrawItem& item : d.draws)
                {
                    const Rhi::GraphicsPipelineState* wanted = d.prepass[item.double_sided ? 1 : 0].get();
                    if (wanted != current)
                    {
                        commands.SetPipelineDepthOnly(*d.root, *wanted, depth_texture);
                        current = wanted;
                    }
                    const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                        item.vertex_index, item.index_index, d.ring_index, d.frame_offset, item.object_offset};
                    commands.SetRootConstants(std::span<const uint32_t>(values));
                    commands.Draw(item.index_count);
                }
            });
    }
}

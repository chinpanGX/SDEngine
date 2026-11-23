#include "pch.h"

#include "RenderPipeline/Passes/WireframePass.h"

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

    void AddWireframePass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output, bool clear,
                          const DeferredPassData& data)
    {
        const DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Wireframe", [output](RenderGraph::RenderGraphBuilder& builder) { builder.Write(output); },
            [output, clear, pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& target = context.GetTexture(output);
                if (clear)
                {
                    // 背景は ClearRenderTarget
                    // でなく、全画面の三角形で塗る（出力の作成時のクリア色と違う色でクリアすると、 Debug Layer
                    // が警告する）。
                    commands.SetDescriptorHeaps(*d.heap);
                    commands.SetPipeline(*d.root, *d.background_fill, target);
                    commands.SetViewportAndScissor(d.width, d.height);
                    const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> fill = {
                        0,
                        0,
                        0,
                        0,
                        0,
                        d.encode_srgb ? 1u : 0u,
                        std::bit_cast<uint32_t>(WIREFRAME_BACKGROUND[0]),
                        std::bit_cast<uint32_t>(WIREFRAME_BACKGROUND[1]),
                        std::bit_cast<uint32_t>(WIREFRAME_BACKGROUND[2])};
                    commands.SetRootConstants(std::span<const uint32_t>(fill));
                    commands.Draw(3);
                }
                if (d.draws.empty())
                {
                    return;
                }
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetPipeline(*d.root, *d.wireframe, target);
                commands.SetViewportAndScissor(d.width, d.height);
                for (const DeferredDrawItem& item : d.draws)
                {
                    const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                        item.vertex_index, item.index_index, d.ring_index, d.frame_offset, item.object_offset};
                    commands.SetRootConstants(std::span<const uint32_t>(values));
                    commands.Draw(item.index_count);
                }
            });
    }
}

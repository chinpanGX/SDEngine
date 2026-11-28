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
            [scene_color, output, pass_data](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(scene_color);
                // 背景の色を塗る画素（深度 0）を決めるために、深度を読む（D-EDT-39）。
                builder.Read(pass_data->targets.depth);
                builder.Write(output);
            },
            [scene_color, output, pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetPipeline(*d.root, *d.tonemap, context.GetTexture(output));
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    context.GetSrvIndex(scene_color),
                    d.encode_srgb ? 1u : 0u,
                    std::bit_cast<uint32_t>(d.exposure),
                    context.GetTexture(d.targets.depth).GetSrvIndex(),
                    d.fill_background ? 1u : 0u,
                    std::bit_cast<uint32_t>(d.background_color.x),
                    std::bit_cast<uint32_t>(d.background_color.y),
                    std::bit_cast<uint32_t>(d.background_color.z)};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

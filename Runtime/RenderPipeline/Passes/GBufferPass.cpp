#include "pch.h"

#include "RenderPipeline/Passes/GBufferPass.h"

#include <array>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddGBufferPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data)
    {
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "GBuffer",
            [depth, pass_data](RenderGraph::RenderGraphBuilder& builder) {
                pass_data->targets = CreateGBufferTargets(builder, pass_data->width, pass_data->height, depth);
                for (const RenderGraph::TextureHandle handle : pass_data->targets.gbuffer)
                {
                    builder.Write(handle);
                }
                builder.Write(pass_data->targets.motion_vectors);
                // 深度は書かないが、描画先の DSV（書き込みの状態）で結ぶ。
                builder.Write(depth, RenderGraph::Access::DepthWrite);
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                std::array<Rhi::Texture*, 5> targets = {
                    &context.GetTexture(d.targets.gbuffer[0]), &context.GetTexture(d.targets.gbuffer[1]),
                    &context.GetTexture(d.targets.gbuffer[2]), &context.GetTexture(d.targets.gbuffer[3]),
                    &context.GetTexture(d.targets.motion_vectors)};
                // クリア色は、一時リソースの作り方（GBuffer.cpp）と同じ 0。
                for (Rhi::Texture* target : targets)
                {
                    commands.ClearRenderTarget(*target, {0.0f, 0.0f, 0.0f, 0.0f});
                }
                if (d.draws.empty())
                {
                    return;
                }
                Rhi::Texture& depth_texture = context.GetTexture(d.targets.depth);
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetViewportAndScissor(d.width, d.height);
                const Rhi::GraphicsPipelineState* current = nullptr;
                for (const DeferredDrawItem& item : d.draws)
                {
                    const Rhi::GraphicsPipelineState* wanted = d.gbuffer[item.double_sided ? 1 : 0].get();
                    if (wanted != current)
                    {
                        commands.SetPipeline(*d.root, *wanted, std::span<Rhi::Texture* const>(targets), depth_texture);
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

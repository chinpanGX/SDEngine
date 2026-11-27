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
                if (d.draws.empty() && d.toon_draws.empty())
                {
                    return;
                }
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetViewportAndScissor(d.width, d.height);
                // ステンシルの印: Lit は 0、MToon（OPAQUE と MASK）は 1。Deferred Lighting は印 1 の画素を飛ばす。
                // ステンシルは深度テストを通った画素だけに書くので、最も手前の物体の値が残る
                // （MToon の手前に Lit があれば 0、なければ 1）。
                const auto draw_list = [&](const std::vector<DeferredDrawItem>& list,
                                           const std::unique_ptr<Rhi::GraphicsPipelineState>(&psos)[2],
                                           uint32_t stencil) {
                    const Rhi::GraphicsPipelineState* current = nullptr;
                    for (const DeferredDrawItem& item : list)
                    {
                        const Rhi::GraphicsPipelineState* wanted = psos[item.double_sided ? 1 : 0].get();
                        if (wanted != current)
                        {
                            commands.SetPipelineDepthOnly(*d.root, *wanted, depth_texture);
                            commands.SetStencilReference(stencil);
                            current = wanted;
                        }
                        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                            item.vertex_index, item.index_index, d.ring_index, d.frame_offset, item.object_offset};
                        // MToon の頂点シェーダが前の頂点バッファも引くので、番号を入れておく（深度には使わない）。
                        // 10 は DrawCommon.hlsli の previous_vertex_buffer_index（11 個目の定数）に対応する。
                        values[10] = item.previous_vertex_index;
                        commands.SetRootConstants(std::span<const uint32_t>(values));
                        commands.Draw(item.index_count);
                    }
                };
                draw_list(d.draws, d.prepass, 0);
                draw_list(d.toon_draws, d.toon_prepass, 1);
            });
    }
}

#include "pch.h"

#include "RenderPipeline/Passes/ShadowMapPass.h"

#include <array>

#include <d3d12.h>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Shadows/ShadowConstants.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // 1 枚の影の深度に、不透明の描画項目を、ring の matrix_offset にある行列で描く。
        void DrawCasters(Rhi::CommandList& commands, const DeferredPassData& d, uint32_t matrix_offset)
        {
            for (const DeferredDrawItem& item : d.draws)
            {
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    item.vertex_index, item.index_index, d.ring_index, matrix_offset, item.object_offset};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(item.index_count);
            }
        }
    }

    void AddShadowMapPass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        const DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Shadow Map",
            [](RenderGraph::RenderGraphBuilder& builder) {
                // 出力のテクスチャはグラフの外にあるので、カリングされないようにする。
                builder.AllowPassCulling(false);
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& cascades = *d.cascade_shadow_map;
                Rhi::Texture& atlas = *d.atlas_shadow_map;
                commands.Transition(cascades, D3D12_RESOURCE_STATE_DEPTH_WRITE);
                commands.Transition(atlas, D3D12_RESOURCE_STATE_DEPTH_WRITE);
                commands.SetDescriptorHeaps(*d.heap);

                const uint32_t cascade_size = d.shadow_settings.resolution;
                for (uint32_t slice = 0; slice < cascades.GetArraySize(); ++slice)
                {
                    commands.ClearShadowMap(cascades, slice);
                    if (slice >= d.shadow_cascade_count || d.draws.empty())
                    {
                        continue;
                    }
                    commands.SetPipelineDepthOnly(*d.root, *d.shadow_caster, cascades, slice);
                    commands.SetViewportAndScissor(cascade_size, cascade_size);
                    DrawCasters(commands, d, d.shadow_offset + slice * static_cast<uint32_t>(sizeof(Matrix4x4)));
                }

                commands.ClearShadowMap(atlas, 0);
                if (!d.shadow_atlas.tiles.empty() && !d.draws.empty())
                {
                    commands.SetPipelineDepthOnly(*d.root, *d.shadow_caster, atlas, 0);
                    for (size_t index = 0; index < d.shadow_atlas.tiles.size(); ++index)
                    {
                        const ShadowAtlasTile& tile = d.shadow_atlas.tiles[index];
                        commands.SetViewportAndScissorRect(tile.x, tile.y, tile.size, tile.size);
                        DrawCasters(commands, d,
                                    d.shadow_offset + static_cast<uint32_t>(sizeof(ShadowConstants)) +
                                        static_cast<uint32_t>(index * sizeof(ShadowTileGpu)));
                    }
                }

                commands.Transition(cascades, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
                                                  D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                commands.Transition(atlas, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
                                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            });
    }
}

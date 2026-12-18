#include "pch.h"

#include "RenderPipeline/Passes/ShadowMapPass.h"

#include <array>
#include <bit>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/ResourceState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Shadows/ShadowConstants.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // 1 枚の影の深度に、不透明の描画項目を、ring の matrix_offset にある行列で描く。Normal Bias は頂点シェーダが、
        // 頂点を法線方向へ normal_scale（Directional は m、Point と Spot は距離 1 あたりの m）だけずらして掛ける。
        // punctual が true なら、ずらす量にライトの位置 light_position からの距離を掛ける。
        void DrawCasters(Rhi::CommandList& commands, const DeferredPassData& d, uint32_t matrix_offset,
                         float normal_scale, const Float3& light_position, bool punctual)
        {
            for (const DeferredDrawItem& item : d.draws)
            {
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    item.vertex_index,
                    item.index_index,
                    d.ring_index,
                    matrix_offset,
                    item.object_offset,
                    std::bit_cast<uint32_t>(normal_scale),
                    std::bit_cast<uint32_t>(light_position.x),
                    std::bit_cast<uint32_t>(light_position.y),
                    std::bit_cast<uint32_t>(light_position.z),
                    punctual ? 1u : 0u};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(item.index_count);
            }
        }
    }

    void AddShadowMapPass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        const auto import = [&graph](std::string_view name, Rhi::Texture& texture) {
            // 作ったばかりのテクスチャ（最初のフレームと、解像度を変えたフレーム）は、深度を書く状態で始まる。
            // 1 度グラフを通したあとは、読む状態で始まる。
            const bool is_new = texture.GetState() == Rhi::ToD3D12State(Rhi::ResourceState::DepthWrite);
            const RenderGraph::TextureHandle handle = graph.ImportTexture(
                name, {.width = texture.GetWidth(),
                       .height = texture.GetHeight(),
                       .format = texture.GetFormat(),
                       .initial_state = is_new ? Rhi::ResourceState::DepthWrite : Rhi::ResourceState::AllShaderResource,
                       .final_state = Rhi::ResourceState::AllShaderResource});
            graph.SetImportedTexture(handle, texture);
            return handle;
        };
        data.graph_inputs.cascade_shadow_map = import("Cascade Shadow Map", *data.cascade_shadow_map);
        data.graph_inputs.atlas_shadow_map = import("Shadow Atlas", *data.atlas_shadow_map);
        const DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Shadow Map",
            [pass_data](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                builder.Write(pass_data->graph_inputs.cascade_shadow_map, RenderGraph::Access::DepthWrite);
                builder.Write(pass_data->graph_inputs.atlas_shadow_map, RenderGraph::Access::DepthWrite);
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& cascades = *d.cascade_shadow_map;
                Rhi::Texture& atlas = *d.atlas_shadow_map;
                commands.SetDescriptorHeaps(*d.heap);

                const uint32_t cascade_size = d.shadow_settings.resolution;
                for (uint32_t slice = 0; slice < cascades.GetArraySize(); ++slice)
                {
                    commands.ClearShadowMap(cascades, slice);
                    if (slice >= d.shadow_cascade_count || d.draws.empty())
                    {
                        continue;
                    }
                    commands.SetPipelineDepthOnly(*d.root, *d.shadow_caster[ShadowDepthBiasLevel(d.directional_bias.x)],
                                                  cascades, slice);
                    commands.SetViewportAndScissor(cascade_size, cascade_size);
                    DrawCasters(commands, d, d.shadow_offset + slice * static_cast<uint32_t>(sizeof(Matrix4x4)),
                                d.directional_bias.y * d.cascade_texel_size[slice], Float3{}, false);
                }

                commands.ClearShadowMap(atlas, 0);
                if (!d.shadow_atlas.tiles.empty() && !d.draws.empty())
                {
                    for (size_t index = 0; index < d.shadow_atlas.tiles.size(); ++index)
                    {
                        const ShadowAtlasTile& tile = d.shadow_atlas.tiles[index];
                        const PunctualShadowBias& bias = d.punctual_biases[tile.light_index];
                        commands.SetPipelineDepthOnly(*d.root, *d.shadow_caster[ShadowDepthBiasLevel(bias.depth_bias)],
                                                      atlas, 0);
                        commands.SetViewportAndScissorRect(tile.x, tile.y, tile.size, tile.size);
                        DrawCasters(commands, d,
                                    d.shadow_offset + static_cast<uint32_t>(sizeof(ShadowConstants)) +
                                        static_cast<uint32_t>(index * sizeof(ShadowTileGpu)),
                                    bias.normal_bias * tile.texel_size_at_unit_distance, bias.position, true);
                    }
                }
            });
    }
}

#include "pch.h"

#include "RenderPipeline/Toon/ToonForwardPass.h"

#include <algorithm>
#include <array>

#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"

namespace SDEngine::RenderPipeline
{
    void AddToonForwardPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data)
    {
        namespace Rhi = RenderHardwareInterface;
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "ToonForward",
            [depth, pass_data](RenderGraph::RenderGraphBuilder& builder) {
                // Scene Color は Deferred Lighting が作ったものに、重ねて描く。Motion Vectors は GBuffer が
                // 作ったものに、MToon の分を書く（消さない）。深度は Depth Prepass の値と EQUAL で比べ、書かない。
                // 描画先の DSV（書き込みの状態）で結ぶ。
                builder.Write(pass_data->scene_color);
                builder.Write(pass_data->targets.motion_vectors);
                builder.Write(depth, RenderGraph::Access::DepthWrite);
                ReadLightingInputs(builder, *pass_data);
                if (pass_data->toon_receive_ssao && pass_data->ambient_occlusion.IsValid())
                {
                    builder.Read(pass_data->ambient_occlusion);
                }
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                if (d.toon_draws.empty())
                {
                    return;
                }
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& scene_color = context.GetTexture(d.scene_color);
                Rhi::Texture& depth_texture = context.GetTexture(d.targets.depth);
                std::array<Rhi::Texture*, 2> targets = {&scene_color, &context.GetTexture(d.targets.motion_vectors)};
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetViewportAndScissor(d.width, d.height);
                const Rhi::GraphicsPipelineState* current = nullptr;
                // アセットでトゥーンが SSAO を受け取るときだけ、AO を渡す（受け取らないときは読ませない）。
                const uint32_t ambient_occlusion_index = d.toon_receive_ssao && d.ambient_occlusion.IsValid()
                                                             ? context.GetSrvIndex(d.ambient_occlusion)
                                                             : 0xFFFFFFFFu;
                for (const DeferredDrawItem& item : d.toon_draws)
                {
                    const Rhi::GraphicsPipelineState* wanted = d.toon[item.double_sided ? 1 : 0].get();
                    if (wanted != current)
                    {
                        commands.SetPipeline(*d.root, *wanted, std::span<Rhi::Texture* const>(targets), depth_texture);
                        current = wanted;
                    }
                    const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                        item.vertex_index,
                        item.index_index,
                        d.ring_index,
                        d.frame_offset,
                        item.object_offset,
                        d.cluster_culler->GetSrvIndex(),
                        d.cluster_constants_offset,
                        d.punctual_lights_offset,
                        d.shadow_offset,
                        d.toon_debug_view,
                        item.previous_vertex_index,
                        d.atmosphere_luts->GetSh9().GetUavIndex(),
                        0,
                        0,
                        0,
                        0,
                        ambient_occlusion_index};
                    commands.SetRootConstants(std::span<const uint32_t>(values));
                    commands.Draw(item.index_count);
                }
            });
    }
}

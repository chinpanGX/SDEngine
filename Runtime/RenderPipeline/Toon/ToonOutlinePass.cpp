#include "pch.h"

#include "RenderPipeline/Toon/ToonOutlinePass.h"

#include <array>

#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"

namespace SDEngine::RenderPipeline
{
    void AddToonOutlinePass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data)
    {
        namespace Rhi = RenderHardwareInterface;
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "ToonOutline",
            [depth, pass_data](RenderGraph::RenderGraphBuilder& builder) {
                // Scene Color と Motion Vectors は Toon Forward のものに重ねて書く。深度は Greater で書く（D-RND-10）。
                builder.Write(pass_data->scene_color);
                builder.Write(pass_data->targets.motion_vectors);
                builder.Write(depth, RenderGraph::Access::DepthWrite);
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                if (d.toon_outline_draws.empty())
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
                for (const DeferredDrawItem& item : d.toon_outline_draws)
                {
                    const Rhi::GraphicsPipelineState* wanted = d.toon_outline.get();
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
                        // 環境の IBL は Toon で使わない（DrawConstants の sh_index から probe_index）
                        0,
                        0,
                        0,
                        0,
                        d.toon_debug_view};
                    commands.SetRootConstants(std::span<const uint32_t>(values));
                    commands.Draw(item.index_count);
                }
            });
    }
}

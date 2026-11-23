#include "pch.h"

#include "RenderPipeline/Passes/DeferredLightingPass.h"

#include <array>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddDeferredLightingPass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Deferred Lighting",
            [pass_data](RenderGraph::RenderGraphBuilder& builder) {
                const GBufferTargets& targets = pass_data->targets;
                for (const RenderGraph::TextureHandle handle : targets.gbuffer)
                {
                    builder.Read(handle);
                }
                builder.Read(targets.depth);
                pass_data->scene_color = builder.Create("Scene Color", {.width = pass_data->width,
                                                                        .height = pass_data->height,
                                                                        .format = SCENE_COLOR_FORMAT,
                                                                        .clear_color = {0.0f, 0.0f, 0.0f, 0.0f}});
                builder.Write(pass_data->scene_color);
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& scene_color = context.GetTexture(d.scene_color);
                Rhi::Texture& depth = context.GetTexture(d.targets.depth);
                // 置き場を使い回す一時リソースは、使う前にクリアで中身を決める（全画素を書くが、D3D12 の約束）。
                // クリア色は、Create のときの 0。
                commands.ClearRenderTarget(scene_color, {0.0f, 0.0f, 0.0f, 0.0f});
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetPipeline(*d.root, *d.lighting, scene_color);
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    d.ring_index,
                    d.frame_offset,
                    context.GetSrvIndex(d.targets.gbuffer[0]),
                    context.GetSrvIndex(d.targets.gbuffer[1]),
                    context.GetSrvIndex(d.targets.gbuffer[2]),
                    context.GetSrvIndex(d.targets.gbuffer[3]),
                    depth.GetSrvIndex(),
                    depth.GetStencilSrvIndex()};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }

    void AddTemporaryOutputCopyPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                    const DeferredPassData& data)
    {
        const DeferredPassData* pass_data = &data;
        const RenderGraph::TextureHandle scene_color = data.scene_color;
        graph.AddPass(
            "Temporary Output",
            [scene_color, output](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(scene_color);
                builder.Write(output);
            },
            [scene_color, output, pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetPipeline(*d.root, *d.output_copy, context.GetTexture(output));
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    context.GetSrvIndex(scene_color), d.encode_srgb ? 1u : 0u};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

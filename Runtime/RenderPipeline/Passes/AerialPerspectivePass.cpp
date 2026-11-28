#include "pch.h"

#include "RenderPipeline/Passes/AerialPerspectivePass.h"

#include <array>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/AerialPerspectiveLut.h"
#include "RenderPipeline/AtmosphereLuts.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddAerialPerspectiveLutPass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "AerialPerspectiveLut", [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                d.aerial_perspective_lut->Record(commands, *d.root, d.ring_index, d.frame_offset,
                                                 d.atmosphere_buffer->GetSrvIndex(), *d.atmosphere_luts);
            });
    }

    void AddAerialPerspectivePass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "AerialPerspective",
            [pass_data](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(pass_data->targets.depth);
                builder.Write(pass_data->scene_color);
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                Rhi::Texture& scene_color = context.GetTexture(d.scene_color);
                Rhi::Texture& depth = context.GetTexture(d.targets.depth);
                commands.SetPipeline(*d.root, *d.aerial_perspective, scene_color);
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    d.ring_index, d.frame_offset, depth.GetSrvIndex(),
                    d.aerial_perspective_lut->GetLut().GetUavIndex()};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

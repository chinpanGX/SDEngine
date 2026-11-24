#include "pch.h"

#include "RenderPipeline/Passes/SkyPass.h"

#include <array>
#include <cstring>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/AtmosphereLuts.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddEnvironmentPass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Environment", [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                DeferredPassData& d = *pass_data;
                const bool rebuilt = !(d.atmosphere_valid && d.atmosphere_params == d.atmosphere_uploaded);
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                if (rebuilt)
                {
                    std::memcpy(d.atmosphere_buffer->Map().data(), d.atmosphere_params.data(),
                                sizeof(d.atmosphere_params));
                    d.atmosphere_uploaded = d.atmosphere_params;
                    d.atmosphere_valid = true;
                    d.atmosphere_luts->Record(commands, *d.root, d.atmosphere_buffer->GetSrvIndex());
                }
                // Reflection Probe は、環境を作り直したときと、プローブの位置が変わったときだけ撮り直す。
                d.reflection_probes->Record(commands, *d.root, d.reflection_probe_data, rebuilt,
                                            d.atmosphere_buffer->GetSrvIndex(),
                                            d.atmosphere_luts->GetSkyView().GetUavIndex());
            });
    }

    void AddSkyPass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Sky",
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
                commands.SetPipeline(*d.root, *d.sky, scene_color);
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    d.ring_index,
                    d.frame_offset,
                    depth.GetSrvIndex(),
                    d.atmosphere_buffer->GetSrvIndex(),
                    d.atmosphere_luts->GetSkyView().GetUavIndex(),
                    d.atmosphere_luts->GetTransmittance().GetUavIndex()};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

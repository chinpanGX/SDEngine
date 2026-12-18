#include "pch.h"

#include "RenderPipeline/Passes/DeferredLightingPass.h"

#include <array>
#include <bit>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"
#include "RenderPipeline/AtmosphereLuts.h"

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
                if (pass_data->ambient_occlusion.IsValid())
                {
                    builder.Read(pass_data->ambient_occlusion);
                }
                if (pass_data->contact_shadows_mask.IsValid())
                {
                    builder.Read(pass_data->contact_shadows_mask);
                }
                if (pass_data->scgi_irradiance.IsValid())
                {
                    builder.Read(pass_data->scgi_irradiance);
                }
                pass_data->scene_color = builder.Create("Scene Color", {.width = pass_data->width,
                                                                        .height = pass_data->height,
                                                                        .format = SCENE_COLOR_FORMAT,
                                                                        .clear_color = {0.0f, 0.0f, 0.0f, 0.0f}});
                builder.Write(pass_data->scene_color);
                ReadLightingInputs(builder, *pass_data);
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
                    depth.GetStencilSrvIndex(),
                    d.cluster_culler->GetSrvIndex(),
                    d.cluster_constants_offset,
                    d.punctual_lights_offset,
                    d.shadow_offset,
                    d.lighting_debug,
                    d.atmosphere_luts->GetSh9().GetUavIndex(),
                    d.atmosphere_luts->GetPrefilter().GetUavIndex(),
                    d.atmosphere_luts->GetDfg().GetUavIndex(),
                    d.reflection_probes->GetProbeSrvIndex(),
                    std::bit_cast<uint32_t>(d.environment_intensity),
                    std::bit_cast<uint32_t>(d.reflection_intensity),
                    d.ambient_occlusion.IsValid() ? context.GetSrvIndex(d.ambient_occlusion) : 0xFFFFFFFFu,
                    std::bit_cast<uint32_t>(d.ao_direct_lighting_strength),
                    d.contact_shadows_mask.IsValid() ? context.GetSrvIndex(d.contact_shadows_mask) : 0xFFFFFFFFu,
                    std::bit_cast<uint32_t>(d.contact_shadows_opacity),
                    d.scgi_irradiance.IsValid() ? context.GetSrvIndex(d.scgi_irradiance) : 0xFFFFFFFFu};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

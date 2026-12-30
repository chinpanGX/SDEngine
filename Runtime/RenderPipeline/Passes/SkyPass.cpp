#include "pch.h"

#include "RenderPipeline/Passes/SkyPass.h"

#include <array>
#include <bit>
#include <cstring>
#include <string_view>
#include <tuple>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/ResourceState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/AtmosphereLuts.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddEnvironmentPass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        static constexpr std::array<std::string_view, LightingGraphInputs::ATMOSPHERE_LUT_COUNT> NAMES = {
            "Transmittance LUT", "Multi-Scattering LUT",  "Sky-View LUT",   "Environment Cube",
            "Environment SH9",   "Environment Prefilter", "Environment DFG"};
        // LUT は UAV のまま読み書きする。最初の Record だけ、作ったときの状態から UAV にする遷移を自分で出す
        // （テストはグラフを使わずに Record を呼ぶ）。グラフには、いつも UAV のバッファとして取り込む。
        const auto buffers = data.atmosphere_luts->GetBuffers();
        static_assert(std::tuple_size_v<decltype(buffers)> == NAMES.size());
        for (size_t index = 0; index < buffers.size(); ++index)
        {
            const RenderGraph::BufferHandle handle =
                graph.ImportBuffer(NAMES[index], {.initial_state = Rhi::ResourceState::UnorderedAccess,
                                                  .final_state = Rhi::ResourceState::UnorderedAccess});
            graph.SetImportedBuffer(handle, *buffers[index]);
            data.graph_inputs.atmosphere_luts[index] = handle;
        }
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Environment",
            [pass_data](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                for (const RenderGraph::BufferHandle handle : pass_data->graph_inputs.atmosphere_luts)
                {
                    builder.Write(handle, RenderGraph::Access::UnorderedAccess);
                }
            },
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
                    d.atmosphere_luts->RecordLuts(commands, *d.root, d.atmosphere_buffer->GetSrvIndex());
                }
                // キューブは、太陽が動いている間だけ 1 フレームに 1 面ずつ作る。最初の 1 回と、太陽の有無か一様な環境の
                // 有無が切り替わったフレーム（シーンが入った最初のフレーム）は全面。
                const auto step =
                    d.cube_schedule.Advance(d.sun_moved, (rebuilt && !d.cube_built) || d.sun_state.IsJump());
                if (rebuilt)
                {
                    d.cube_built = true;
                }
                d.atmosphere_luts->RecordCube(commands, *d.root, d.atmosphere_buffer->GetSrvIndex(), step.faces,
                                              step.swap);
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
                ReadAtmosphereLuts(builder, *pass_data);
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
                    d.atmosphere_luts->GetTransmittance().GetUavIndex(),
                    d.fill_background ? 1u : 0u,
                    std::bit_cast<uint32_t>(d.background_color.x),
                    std::bit_cast<uint32_t>(d.background_color.y),
                    std::bit_cast<uint32_t>(d.background_color.z)};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

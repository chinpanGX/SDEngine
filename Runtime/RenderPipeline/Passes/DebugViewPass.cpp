#include "pch.h"

#include "RenderPipeline/Passes/DebugViewPass.h"

#include <array>

#include "Core/Assert.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    void AddDebugViewPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output, DebugViewMode mode,
                          DeferredPassData& data)
    {
        Check(mode != DebugViewMode::None, "デバッグ表示のパスは、None 以外のモードで登録する");
        DeferredPassData* pass_data = &data;
        const auto mode_value = static_cast<uint32_t>(mode);
        graph.AddPass(
            "Debug View",
            [pass_data](RenderGraph::RenderGraphBuilder& builder) {
                const GBufferTargets& targets = pass_data->targets;
                builder.Read(targets.gbuffer[0]);
                builder.Read(targets.gbuffer[1]);
                builder.Read(targets.gbuffer[2]);
                builder.Read(targets.depth);
                if (pass_data->ambient_occlusion.IsValid())
                {
                    builder.Read(pass_data->ambient_occlusion);
                }
                pass_data->debug_view = builder.Create("Debug View", {.width = pass_data->width,
                                                                      .height = pass_data->height,
                                                                      .format = DEBUG_VIEW_FORMAT,
                                                                      .clear_color = {0.0f, 0.0f, 0.0f, 0.0f}});
                builder.Write(pass_data->debug_view);
            },
            [pass_data, mode_value](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                Rhi::Texture& target = context.GetTexture(d.debug_view);
                Rhi::Texture& depth = context.GetTexture(d.targets.depth);
                // 置き場を使い回す一時リソースは、使う前にクリアで中身を決める（全画素を書くが、D3D12 の約束）。
                commands.ClearRenderTarget(target, {0.0f, 0.0f, 0.0f, 0.0f});
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetPipeline(*d.root, *d.debug_view_pso, target);
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    context.GetSrvIndex(d.targets.gbuffer[0]),
                    context.GetSrvIndex(d.targets.gbuffer[2]),
                    depth.GetSrvIndex(),
                    mode_value,
                    0,
                    0,
                    0,
                    0,
                    0,
                    context.GetSrvIndex(d.targets.gbuffer[1]),
                    d.ambient_occlusion.IsValid() ? context.GetSrvIndex(d.ambient_occlusion) : 0xFFFFFFFFu};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
        graph.AddPass(
            "Debug View Present",
            [pass_data, output](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(pass_data->debug_view);
                builder.Write(output);
            },
            [pass_data, output](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                commands.SetPipeline(*d.root, *d.debug_present, context.GetTexture(output));
                commands.SetViewportAndScissor(d.width, d.height);
                const std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {
                    0, 0, 0, 0, context.GetSrvIndex(d.debug_view), d.encode_srgb ? 1u : 0u};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

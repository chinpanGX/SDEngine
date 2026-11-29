#include "pch.h"

#include "RenderPipeline/Debug/PostTaaDebugPasses.h"

#include <array>
#include <bit>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        using RootValues = std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT>;

        // Final と同じ矩形に書く（Scene View は出力の一部に入れる）。
        void SetOutputViewport(Rhi::CommandList& commands, const PostProcessViewState& s)
        {
            if (s.output_width != 0)
            {
                commands.SetViewportAndScissorRect(s.output_x, s.output_y, s.output_width, s.output_height);
            }
            else
            {
                commands.SetViewportAndScissor(s.width, s.height);
            }
        }

        // TAA を掛けたフレームか（履歴のハンドルはこのフレームのグラフのものだけが有効）。
        bool HasTaaHistory(const PostProcessViewState& s)
        {
            return s.taa_inputs.history != nullptr && s.taa_history.IsValid();
        }
    }

    void AddMotionVectorDebugPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                  DeferredPassData& data, PostProcessViewState& post)
    {
        DeferredPassData* d = &data;
        PostProcessViewState* s = &post;
        graph.AddPass(
            "Motion Vectors Debug",
            [d, output](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(d->targets.motion_vectors);
                builder.Write(output);
            },
            [d, s, output](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d->heap);
                commands.SetPipeline(*d->root, *d->motion_vector_debug, context.GetTexture(output));
                SetOutputViewport(commands, *s);
                const RootValues values = {context.GetSrvIndex(d->targets.motion_vectors), d->width, d->height,
                                           d->encode_srgb ? 1u : 0u};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }

    void AddTaaHistoryRejectionDebugPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                         DeferredPassData& data, PostProcessViewState& post)
    {
        DeferredPassData* d = &data;
        PostProcessViewState* s = &post;
        const bool has_history = HasTaaHistory(post);
        graph.AddPass(
            "TAA History Rejection Debug",
            [s, output, has_history](RenderGraph::RenderGraphBuilder& builder) {
                if (has_history)
                {
                    builder.Read(s->taa_inputs.scene_color);
                    builder.Read(s->taa_inputs.motion_vectors);
                    builder.Read(s->taa_inputs.depth);
                    builder.Read(s->taa_history);
                }
                builder.Write(output);
            },
            [d, s, output, has_history](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d->heap);
                commands.SetPipeline(*d->root, *d->taa_rejection_debug, context.GetTexture(output));
                SetOutputViewport(commands, *s);
                RootValues values{};
                if (has_history)
                {
                    values[0] = context.GetSrvIndex(s->taa_inputs.scene_color);
                    values[1] = context.GetSrvIndex(s->taa_history);
                    values[2] = context.GetSrvIndex(s->taa_inputs.motion_vectors);
                    values[3] = context.GetSrvIndex(s->taa_inputs.depth);
                    values[4] = s->exposure_state->GetSrvIndex();
                    values[7] = s->taa_history_valid ? 1u : 0u;
                }
                values[5] = d->width;
                values[6] = d->height;
                values[8] = d->encode_srgb ? 1u : 0u;
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }

    void AddExposureHistogramDebugPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                       DeferredPassData& data, PostProcessViewState& post)
    {
        DeferredPassData* d = &data;
        PostProcessViewState* s = &post;
        graph.AddPass(
            "Exposure Histogram Debug", [output](RenderGraph::RenderGraphBuilder& builder) { builder.Write(output); },
            [d, s, output](RenderGraph::RenderGraphContext& context) {
                const ExposureSettings& settings = s->exposure_state->GetSettings();
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d->heap);
                commands.SetPipeline(*d->root, *d->exposure_histogram_debug, context.GetTexture(output));
                SetOutputViewport(commands, *s);
                const RootValues values = {s->exposure_state->GetSrvIndex(),
                                           std::bit_cast<uint32_t>(settings.low_percent),
                                           std::bit_cast<uint32_t>(settings.high_percent),
                                           settings.mode == 1 ? 1u : 0u, // ExposureMode::Automatic
                                           d->encode_srgb ? 1u : 0u,
                                           std::bit_cast<uint32_t>(EXPOSURE_HISTOGRAM_EV_MIN),
                                           std::bit_cast<uint32_t>(EXPOSURE_HISTOGRAM_EV_MAX)};
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
    }
}

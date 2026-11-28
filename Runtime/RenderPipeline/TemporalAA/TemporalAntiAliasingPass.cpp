#include "pch.h"

#include "RenderPipeline/TemporalAA/TemporalAntiAliasingPass.h"

#include <array>
#include <bit>
#include <span>
#include <utility>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        constexpr Rhi::Format HISTORY_FORMAT = Rhi::Format::Rgba16Float;
        constexpr std::array<float, 4> HISTORY_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 0.0f};
    }

    Result<void> CreateTemporalAntiAliasingPipeline(Rhi::Device& device, const Rhi::RootSignature& root,
                                                    Rhi::ShaderCompiler& compiler,
                                                    const std::filesystem::path& shader_directory,
                                                    PostProcessViewState& state)
    {
        auto pipeline =
            MakeFullscreenPipeline(device, root, compiler, shader_directory, "TemporalAA.hlsl", HISTORY_FORMAT);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        state.temporal_aa = std::move(*pipeline);
        return {};
    }

    Result<void> EnsureTemporalHistory(Rhi::Device& device, Rhi::DescriptorHeap& heap, Rhi::FrameResources& frames,
                                       TemporalHistory& history, uint32_t width, uint32_t height)
    {
        const uint64_t completed = frames.GetCompletedFenceValue();
        std::erase_if(history.retired, [&heap, completed](TemporalHistory::Retired& entry) {
            if (entry.fence_value > completed)
            {
                return false;
            }
            heap.FreeResourceIndex(entry.texture->GetSrvIndex(), entry.fence_value);
            return true;
        });
        if (history.color[0] && history.color[1] && history.width == width && history.height == height)
        {
            return {};
        }
        history.valid = false;
        for (std::unique_ptr<Rhi::Texture>& texture : history.color)
        {
            auto created = Rhi::Texture::CreateRenderTarget(device, width, height, HISTORY_FORMAT, HISTORY_CLEAR_COLOR);
            if (!created)
            {
                return std::unexpected(created.error());
            }
            if (const auto srv = created.value()->CreateSrv(heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            if (texture)
            {
                // 前のフレームのコマンドが使っているかもしれないので、GPU の完了まで待ってから解放する。
                history.retired.push_back({.texture = std::move(texture), .fence_value = frames.GetFrameFenceValue()});
            }
            texture = std::move(*created);
        }
        history.width = width;
        history.height = height;
        return {};
    }

    RenderGraph::TextureHandle AddTemporalAntiAliasingPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state,
                                                           const TemporalAntiAliasingInputs& inputs)
    {
        TemporalHistory& history = *inputs.history;
        const RenderGraph::ImportedTextureDesc description = {.width = history.width,
                                                              .height = history.height,
                                                              .format = HISTORY_FORMAT,
                                                              .initial_state = Rhi::ResourceState::RenderTarget,
                                                              .final_state = Rhi::ResourceState::RenderTarget};
        PostProcessViewState* s = &state;
        s->taa_inputs = inputs;
        s->taa_history_valid = history.valid;
        s->taa_output = graph.ImportTexture("TAA Output", description);
        graph.SetImportedTexture(s->taa_output, *history.color[history.write_index]);
        s->taa_history = {};
        if (history.valid)
        {
            // 履歴が無効なフレームは、読む側（中身が決まっていない）に触れない。
            s->taa_history = graph.ImportTexture("TAA History", description);
            graph.SetImportedTexture(s->taa_history, *history.color[history.write_index ^ 1u]);
        }
        graph.AddPass(
            "Temporal Anti-Aliasing",
            [s](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(s->taa_inputs.scene_color);
                builder.Read(s->taa_inputs.motion_vectors);
                builder.Read(s->taa_inputs.depth);
                if (s->taa_history.IsValid())
                {
                    builder.Read(s->taa_history);
                }
                builder.Write(s->taa_output);
            },
            [s](RenderGraph::RenderGraphContext& context) {
                // TemporalAA.hlsl の cbuffer（スカラーだけ）。
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s->heap);
                // 作ったばかりの RT は、最初に Clear か Discard をしないと Draw できない（Debug Layer の ID 1422）。
                // 全画面を上書きするので、毎フレーム消しても結果は変わらない。
                commands.ClearRenderTarget(context.GetTexture(s->taa_output), {0.0f, 0.0f, 0.0f, 0.0f});
                commands.SetPipeline(*s->root, *s->temporal_aa, context.GetTexture(s->taa_output));
                commands.SetViewportAndScissor(s->width, s->height);
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                values[0] = context.GetSrvIndex(s->taa_inputs.scene_color);
                values[1] = s->taa_history.IsValid() ? context.GetSrvIndex(s->taa_history) : 0u;
                values[2] = context.GetSrvIndex(s->taa_inputs.motion_vectors);
                values[3] = context.GetSrvIndex(s->taa_inputs.depth);
                values[4] = s->exposure_state->GetSrvIndex();
                values[5] = s->width;
                values[6] = s->height;
                values[7] = s->taa_history_valid ? 1u : 0u;
                values[8] = std::bit_cast<uint32_t>(s->taa_inputs.frame_influence);
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
        history.write_index ^= 1u;
        ++history.frame_index;
        history.valid = true;
        return s->taa_output;
    }
}

#include "pch.h"

#include "RenderPipeline/Upscale/TaauUpscaler.h"

#include <array>
#include <bit>
#include <span>
#include <utility>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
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
        // TemporalAntiAliasingPass.cpp の履歴と同じ形式（EnsureTemporalHistory が作る）。
        constexpr Rhi::Format HISTORY_FORMAT = Rhi::Format::Rgba16Float;
    }

    TaauUpscaler::~TaauUpscaler() = default;

    Result<std::unique_ptr<TaauUpscaler>> TaauUpscaler::Create(Rhi::Device& device, const Rhi::RootSignature& root,
                                                               Rhi::ShaderCompiler& compiler,
                                                               const std::filesystem::path& shader_directory)
    {
        // MakeFullscreenPipeline は PostProcess の下から探すので、Upscale へは 1 つ上がる。
        auto pipeline =
            MakeFullscreenPipeline(device, root, compiler, shader_directory, "../Upscale/Taau.hlsl", HISTORY_FORMAT);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        std::unique_ptr<TaauUpscaler> upscaler(new TaauUpscaler());
        upscaler->m_Pipeline = std::move(*pipeline);
        return upscaler;
    }

    RenderGraph::TextureHandle TaauUpscaler::AddUpscalePass(RenderGraph::RenderGraph& graph,
                                                            PostProcessViewState& state, const UpscaleInputs& inputs)
    {
        TemporalHistory& history = *inputs.history;
        const RenderGraph::ImportedTextureDesc description = {.width = history.width,
                                                              .height = history.height,
                                                              .format = HISTORY_FORMAT,
                                                              .initial_state = Rhi::ResourceState::RenderTarget,
                                                              .final_state = Rhi::ResourceState::RenderTarget};
        m_State = &state;
        m_Inputs = inputs;
        // Advance はグラフの実行より先に走るので、進める前の数を控える（実行のときに履歴から読むと 1 多い）。
        m_HistoryFrames = history.valid ? history.accumulated_frames : 0;
        m_Output = graph.ImportTexture("TAAU Output", description);
        graph.SetImportedTexture(m_Output, *history.color[history.write_index]);
        m_History = {};
        if (history.valid)
        {
            m_History = graph.ImportTexture("TAAU History", description);
            graph.SetImportedTexture(m_History, *history.color[history.write_index ^ 1u]);
        }
        graph.AddPass(
            "Temporal Anti-Aliasing Upscale",
            [this](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(m_Inputs.scene_color);
                builder.Read(m_Inputs.motion_vectors);
                builder.Read(m_Inputs.depth);
                if (m_History.IsValid())
                {
                    builder.Read(m_History);
                }
                builder.Write(m_Output);
            },
            [this](RenderGraph::RenderGraphContext& context) {
                // Taau.hlsl の cbuffer（スカラーだけ）。
                const PostProcessViewState& s = *m_State;
                const TemporalHistory& output = *m_Inputs.history;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*s.heap);
                // 作ったばかりの RT は、最初に Clear か Discard をしないと Draw できない（Debug Layer の ID 1422）。
                commands.ClearRenderTarget(context.GetTexture(m_Output), {0.0f, 0.0f, 0.0f, 0.0f});
                commands.SetPipeline(*s.root, *m_Pipeline, context.GetTexture(m_Output));
                commands.SetViewportAndScissor(output.width, output.height);
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values{};
                values[0] = context.GetSrvIndex(m_Inputs.scene_color);
                values[1] = m_History.IsValid() ? context.GetSrvIndex(m_History) : 0u;
                values[2] = context.GetSrvIndex(m_Inputs.motion_vectors);
                values[3] = context.GetSrvIndex(m_Inputs.depth);
                values[4] = s.exposure_state->GetSrvIndex();
                values[5] = output.width;
                values[6] = output.height;
                values[7] = m_HistoryFrames;
                values[8] = std::bit_cast<uint32_t>(m_Inputs.frame_influence);
                values[9] = m_Inputs.input_width;
                values[10] = m_Inputs.input_height;
                values[11] = std::bit_cast<uint32_t>(m_Inputs.jitter.x);
                values[12] = std::bit_cast<uint32_t>(m_Inputs.jitter.y);
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(3);
            });
        history.Advance();
        return m_Output;
    }
}

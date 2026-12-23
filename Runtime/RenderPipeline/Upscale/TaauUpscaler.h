#pragma once

#include <filesystem>
#include <memory>

#include "Core/Result.h"
#include "RenderPipeline/Upscale/IUpscaler.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class GraphicsPipelineState;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    // TAAU（Temporal Anti-Aliasing Upscale）。TAA と同じ履歴の混ぜ方で、出力の大きさの履歴に内部解像度の色を
    // 混ぜる（Shaders/Upscale/Taau.hlsl）。どの GPU でも使える最後の候補。
    class TaauUpscaler final : public IUpscaler
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<TaauUpscaler>> Create(
            RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);

        ~TaauUpscaler() override;

        [[nodiscard]] UpscalerKind GetKind() const noexcept override
        {
            return UpscalerKind::TemporalAntiAliasingUpscale;
        }
        [[nodiscard]] bool IsAvailable() const noexcept override
        {
            return true;
        }
        [[nodiscard]] RenderGraph::TextureHandle AddUpscalePass(RenderGraph::RenderGraph& graph,
                                                                PostProcessViewState& state,
                                                                const UpscaleInputs& inputs) override;

      private:
        TaauUpscaler() = default;

        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> m_Pipeline;
        // 1 フレームの値。パスの execute がこのオブジェクトから読む。
        PostProcessViewState* m_State = nullptr;
        UpscaleInputs m_Inputs;
        RenderGraph::TextureHandle m_History;
        RenderGraph::TextureHandle m_Output;
        uint32_t m_HistoryFrames = 0;
    };
}

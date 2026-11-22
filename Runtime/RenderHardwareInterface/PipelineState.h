#pragma once
#include <memory>
#include <optional>
#include <wrl/client.h>
#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"

struct ID3D12PipelineState;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class RootSignature;
    struct ShaderBinary;

    struct GraphicsPipelineOptions
    {
        // 値があるときは、その形式の深度で Reverse-Z の深度テストをする（比較は GREATER、書き込みあり。D-CNV-02）。
        // 無いときは深度を使わない。
        std::optional<Format> depth_format;
        // true なら裏面も描く（カリングなし）。既定は裏面を捨てる（表は時計回り）。
        bool double_sided = false;
    };

    class GraphicsPipelineState
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<GraphicsPipelineState>> Create(Device& device,
                                                                                   const RootSignature& root,
                                                                                   const ShaderBinary& vertex,
                                                                                   const ShaderBinary& pixel,
                                                                                   Format format);
        [[nodiscard]] static Result<std::unique_ptr<GraphicsPipelineState>> Create(
            Device& device, const RootSignature& root, const ShaderBinary& vertex, const ShaderBinary& pixel,
            Format format, const GraphicsPipelineOptions& options);
        ~GraphicsPipelineState();
        GraphicsPipelineState(const GraphicsPipelineState&) = delete;
        GraphicsPipelineState& operator=(const GraphicsPipelineState&) = delete;
        [[nodiscard]] ID3D12PipelineState* Get() const noexcept
        {
            return this->handle.Get();
        }

      private:
        GraphicsPipelineState() = default;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> handle;
    };
}

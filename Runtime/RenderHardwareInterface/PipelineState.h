#pragma once
#include <memory>
#include <wrl/client.h>
#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"

struct ID3D12PipelineState;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class RootSignature;
    struct ShaderBinary;
    class GraphicsPipelineState
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<GraphicsPipelineState>> Create(Device& device,
                                                                                   const RootSignature& root,
                                                                                   const ShaderBinary& vertex,
                                                                                   const ShaderBinary& pixel,
                                                                                   Format format);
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

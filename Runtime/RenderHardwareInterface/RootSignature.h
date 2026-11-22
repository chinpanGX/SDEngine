#pragma once
#include <memory>
#include <wrl/client.h>
#include "Core/Result.h"

struct ID3D12RootSignature;

namespace SDEngine::RenderHardwareInterface
{
    class Device;

    class RootSignature
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<RootSignature>> Create(Device& device);
        ~RootSignature();
        RootSignature(const RootSignature&) = delete;
        RootSignature& operator=(const RootSignature&) = delete;
        [[nodiscard]] ID3D12RootSignature* Get() const noexcept
        {
            return this->handle.Get();
        }
        static constexpr uint32_t CONSTANT_COUNT = 24;

      private:
        RootSignature() = default;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> handle;
    };
}

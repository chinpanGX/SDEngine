#pragma once
#include <cstdint>
#include <memory>
#include <wrl/client.h>
#include "Core/Result.h"

struct ID3D12DescriptorHeap;

namespace SDEngine::RenderHardwareInterface
{
    class Device;

    // シェーダから見える CBV/SRV/UAV のヒープとサンプラのヒープ（SM 6.6 の bindless。D-ENG-03）。
    // FR-RHI-02 のルートシグネチャのフラグが、ヒープを結びつけることを求めるので最小の形を先に作る（D-PH-17）。
    // 番号の割り当て（DescriptorIndex）は FR-RHI-04 で足す。
    class DescriptorHeap
    {
      public:
        static constexpr uint32_t RESOURCE_CAPACITY = 65536;
        // シェーダから見えるサンプラのヒープの上限。
        static constexpr uint32_t SAMPLER_CAPACITY = 2048;

        [[nodiscard]] static Result<std::unique_ptr<DescriptorHeap>> Create(Device& device);
        ~DescriptorHeap();
        DescriptorHeap(const DescriptorHeap&) = delete;
        DescriptorHeap& operator=(const DescriptorHeap&) = delete;

        [[nodiscard]] ID3D12DescriptorHeap* GetResourceHeap() const noexcept
        {
            return this->resource_heap.Get();
        }
        [[nodiscard]] ID3D12DescriptorHeap* GetSamplerHeap() const noexcept
        {
            return this->sampler_heap.Get();
        }

      private:
        DescriptorHeap() = default;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> resource_heap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> sampler_heap;
    };
}

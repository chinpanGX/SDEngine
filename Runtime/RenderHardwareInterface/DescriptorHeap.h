#pragma once
#include <cstdint>
#include <memory>
#include <wrl/client.h>
#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"

struct ID3D12DescriptorHeap;
struct D3D12_CPU_DESCRIPTOR_HANDLE;

namespace SDEngine::RenderHardwareInterface
{
    class Device;

    // シェーダから見える CBV/SRV/UAV のヒープとサンプラのヒープ（SM 6.6 の bindless。D-ENG-03）。
    // FR-RHI-02 のルートシグネチャのフラグが、ヒープを結びつけることを求めるので最小の形を先に作った（D-PH-17）。
    // CBV/SRV/UAV の番号は割り当てて使い回す。サンプラの番号は、Samplers.h の決まった番号を使う。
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

        // 空きが無ければ失敗（E_OUTOFMEMORY）。
        [[nodiscard]] Result<DescriptorIndex> AllocateResourceIndex();
        // fence_value は、その番号を使っていた最後のフレームの信号の値。GPU がそれを過ぎるまで、同じ番号を渡さない。
        void FreeResourceIndex(DescriptorIndex index, uint64_t fence_value);
        void ReclaimResourceIndices(uint64_t completed_fence_value);
        [[nodiscard]] uint32_t GetLiveResourceIndexCount() const noexcept;

        [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE GetResourceCpuHandle(DescriptorIndex index) const noexcept;
        [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE GetSamplerCpuHandle(DescriptorIndex index) const noexcept;

      private:
        DescriptorHeap();
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> resource_heap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> sampler_heap;
        DescriptorIndexAllocator resource_indices;
        uint32_t resource_increment = 0;
        uint32_t sampler_increment = 0;
    };
}

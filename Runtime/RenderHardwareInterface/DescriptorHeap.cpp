#include "pch.h"

#include "RenderHardwareInterface/DescriptorHeap.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    DescriptorHeap::DescriptorHeap() : resource_indices(RESOURCE_CAPACITY)
    {
    }

    DescriptorHeap::~DescriptorHeap() = default;

    Result<std::unique_ptr<DescriptorHeap>> DescriptorHeap::Create(Device& device)
    {
        std::unique_ptr<DescriptorHeap> heap(new DescriptorHeap());
        const D3D12_DESCRIPTOR_HEAP_DESC resource_desc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, RESOURCE_CAPACITY,
                                                       D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        HRESULT hr = device.GetD3D12Device()->CreateDescriptorHeap(&resource_desc, IID_PPV_ARGS(&heap->resource_heap));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        const D3D12_DESCRIPTOR_HEAP_DESC sampler_desc{D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, SAMPLER_CAPACITY,
                                                      D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        hr = device.GetD3D12Device()->CreateDescriptorHeap(&sampler_desc, IID_PPV_ARGS(&heap->sampler_heap));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        heap->resource_increment =
            device.GetD3D12Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        heap->sampler_increment =
            device.GetD3D12Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
        return heap;
    }

    Result<DescriptorIndex> DescriptorHeap::AllocateResourceIndex()
    {
        const auto index = this->resource_indices.Allocate();
        if (!index)
        {
            return std::unexpected(E_OUTOFMEMORY);
        }
        return *index;
    }

    void DescriptorHeap::FreeResourceIndex(DescriptorIndex index, uint64_t fence_value)
    {
        this->resource_indices.Free(index, fence_value);
    }

    void DescriptorHeap::ReclaimResourceIndices(uint64_t completed_fence_value)
    {
        this->resource_indices.Reclaim(completed_fence_value);
    }

    uint32_t DescriptorHeap::GetLiveResourceIndexCount() const noexcept
    {
        return this->resource_indices.GetLiveCount();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE DescriptorHeap::GetResourceCpuHandle(DescriptorIndex index) const noexcept
    {
        Check(index < RESOURCE_CAPACITY, "ディスクリプタの番号がヒープの外");
        D3D12_CPU_DESCRIPTOR_HANDLE handle = this->resource_heap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(index) * this->resource_increment;
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE DescriptorHeap::GetSamplerCpuHandle(DescriptorIndex index) const noexcept
    {
        Check(index < SAMPLER_CAPACITY, "サンプラの番号がヒープの外");
        D3D12_CPU_DESCRIPTOR_HANDLE handle = this->sampler_heap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(index) * this->sampler_increment;
        return handle;
    }
}

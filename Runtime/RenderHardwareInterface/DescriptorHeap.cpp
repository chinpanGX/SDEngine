#include "pch.h"

#include "RenderHardwareInterface/DescriptorHeap.h"

#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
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
        return heap;
    }
}

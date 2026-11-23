#include "pch.h"

#include "RenderHardwareInterface/MemoryAllocator.h"

#include <D3D12MemAlloc.h>

namespace SDEngine::RenderHardwareInterface
{
    MemoryAllocation::MemoryAllocation(D3D12MA::Allocation* raw_allocation) noexcept : allocation(raw_allocation)
    {
    }

    MemoryAllocation::~MemoryAllocation()
    {
        if (this->allocation != nullptr)
        {
            this->allocation->Release();
        }
    }

    MemoryAllocation::MemoryAllocation(MemoryAllocation&& other) noexcept
        : allocation(std::exchange(other.allocation, nullptr))
    {
    }

    MemoryAllocation& MemoryAllocation::operator=(MemoryAllocation&& other) noexcept
    {
        if (this != &other)
        {
            if (this->allocation != nullptr)
            {
                this->allocation->Release();
            }
            this->allocation = std::exchange(other.allocation, nullptr);
        }
        return *this;
    }

    ID3D12Resource* MemoryAllocation::GetResource() const noexcept
    {
        return this->allocation == nullptr ? nullptr : this->allocation->GetResource();
    }

    ID3D12Heap* MemoryAllocation::GetHeap() const noexcept
    {
        return this->allocation == nullptr ? nullptr : this->allocation->GetHeap();
    }

    MemoryAllocator::~MemoryAllocator()
    {
        if (this->allocator != nullptr)
        {
            this->allocator->Release();
        }
    }

    Result<std::unique_ptr<MemoryAllocator>> MemoryAllocator::Create(ID3D12Device& device, IDXGIAdapter1& adapter)
    {
        std::unique_ptr<MemoryAllocator> memory_allocator(new MemoryAllocator());
        memory_allocator->d3d12_device = &device;
        D3D12MA::ALLOCATOR_DESC desc = {};
        desc.Flags = D3D12MA::ALLOCATOR_FLAG_NONE;
        desc.pDevice = &device;
        desc.pAdapter = &adapter;
        const HRESULT hr = D3D12MA::CreateAllocator(&desc, &memory_allocator->allocator);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return memory_allocator;
    }

    Result<MemoryAllocation> MemoryAllocator::CreateResource(const D3D12_RESOURCE_DESC& desc, uint32_t heap_type,
                                                             uint32_t initial_state,
                                                             const D3D12_CLEAR_VALUE* clear_value)
    {
        D3D12MA::ALLOCATION_DESC allocation_desc = {};
        allocation_desc.HeapType = static_cast<D3D12_HEAP_TYPE>(heap_type);
        D3D12MA::Allocation* allocation = nullptr;
        const HRESULT hr =
            this->allocator->CreateResource(&allocation_desc, &desc, static_cast<D3D12_RESOURCE_STATES>(initial_state),
                                            clear_value, &allocation, IID_NULL, nullptr);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return MemoryAllocation(allocation);
    }

    Result<MemoryAllocation> MemoryAllocator::AllocateHeapMemory(uint64_t size, uint64_t alignment, HeapContent content)
    {
        D3D12MA::ALLOCATION_DESC allocation_desc = {};
        allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        // 種類のフラグを必ず付ける（Tier 1 では必須。Tier 2 でも付けて、基準機の Tier に依存しない）。
        allocation_desc.ExtraHeapFlags = content == HeapContent::RenderTargetAndDepthTextures
                                             ? D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES
                                             : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
        const D3D12_RESOURCE_ALLOCATION_INFO info = {.SizeInBytes = size, .Alignment = alignment};
        D3D12MA::Allocation* allocation = nullptr;
        const HRESULT hr = this->allocator->AllocateMemory(&allocation_desc, &info, &allocation);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return MemoryAllocation(allocation);
    }

    Result<Microsoft::WRL::ComPtr<ID3D12Resource>> MemoryAllocator::CreatePlacedTexture(
        const MemoryAllocation& heap, uint64_t offset, const D3D12_RESOURCE_DESC& desc, uint32_t initial_state,
        const D3D12_CLEAR_VALUE* clear_value)
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        const HRESULT hr = this->allocator->CreateAliasingResource(heap.allocation, offset, &desc,
                                                                   static_cast<D3D12_RESOURCE_STATES>(initial_state),
                                                                   clear_value, IID_PPV_ARGS(&resource));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return resource;
    }

    ResourceAllocationInfo MemoryAllocator::GetTextureAllocationInfo(const D3D12_RESOURCE_DESC& desc) const
    {
        const D3D12_RESOURCE_ALLOCATION_INFO info = this->d3d12_device->GetResourceAllocationInfo(0, 1, &desc);
        return {.size = info.SizeInBytes, .alignment = info.Alignment};
    }

    D3D12MA::Allocator& MemoryAllocator::GetNativeAllocator() noexcept
    {
        return *this->allocator;
    }

    MemoryStatistics MemoryAllocator::GetStatistics() const
    {
        D3D12MA::TotalStatistics total = {};
        this->allocator->CalculateStatistics(&total);
        return {.allocation_bytes = total.Total.Stats.AllocationBytes,
                .allocation_count = static_cast<uint32_t>(total.Total.Stats.AllocationCount)};
    }
}

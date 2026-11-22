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
        const HRESULT hr = this->allocator->CreateResource(&allocation_desc, &desc,
                                                           static_cast<D3D12_RESOURCE_STATES>(initial_state),
                                                           clear_value, &allocation, IID_NULL, nullptr);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return MemoryAllocation(allocation);
    }

    MemoryStatistics MemoryAllocator::GetStatistics() const
    {
        D3D12MA::TotalStatistics total = {};
        this->allocator->CalculateStatistics(&total);
        return {.allocation_bytes = total.Total.Stats.AllocationBytes,
                .allocation_count = static_cast<uint32_t>(total.Total.Stats.AllocationCount)};
    }
}

#include "pch.h"

#include "RenderHardwareInterface/CommandAllocatorPool.h"

namespace SDEngine::RenderHardwareInterface
{
    CommandAllocatorPool::~CommandAllocatorPool() = default;

    Result<std::unique_ptr<CommandAllocatorPool>> CommandAllocatorPool::Create(ID3D12Device& device,
                                                                               uint32_t reserve_count, QueueKind kind)
    {
        std::unique_ptr<CommandAllocatorPool> pool(new CommandAllocatorPool());
        pool->device = &device;
        pool->kind = kind;
        pool->pending.reserve(reserve_count);
        return pool;
    }

    Result<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>> CommandAllocatorPool::Acquire(uint64_t completed_fence_value)
    {
        if (!this->pending.empty() && this->pending.front().fence_value <= completed_fence_value)
        {
            Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator = std::move(this->pending.front().allocator);
            this->pending.erase(this->pending.begin());
            const HRESULT hr = allocator->Reset();
            if (FAILED(hr))
            {
                return std::unexpected(hr);
            }
            return allocator;
        }

        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        const HRESULT hr = this->device->CreateCommandAllocator(
            this->kind == QueueKind::Compute ? D3D12_COMMAND_LIST_TYPE_COMPUTE : D3D12_COMMAND_LIST_TYPE_DIRECT,
            IID_PPV_ARGS(&allocator));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return allocator;
    }

    void CommandAllocatorPool::Release(Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator, uint64_t fence_value)
    {
        this->pending.push_back({.allocator = std::move(allocator), .fence_value = fence_value});
    }
}

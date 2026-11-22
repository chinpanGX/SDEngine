#pragma once

#include <cstdint>
#include <memory>

#include "Core/Result.h"

struct ID3D12Device;
struct ID3D12Resource;
struct IDXGIAdapter1;
struct D3D12_RESOURCE_DESC;
struct D3D12_CLEAR_VALUE;

// D3D12MemAlloc.h は d3d12.h を読むので、公開ヘッダでは前方宣言にとどめる（cpp-runtime.md）。
namespace D3D12MA
{
    class Allocator;
    class Allocation;
}

namespace SDEngine::RenderHardwareInterface
{
    // 確保中のメモリ。受け入れ条件（FR-RHI-03）は、この 2 つがフレームをまたいで変わらないこと。
    struct MemoryStatistics
    {
        uint64_t allocation_bytes = 0;
        uint32_t allocation_count = 0;
    };

    // 確保 1 つ。MemoryAllocator より先に壊す（D3D12MA の決まり）。
    class MemoryAllocation
    {
      public:
        MemoryAllocation() = default;
        ~MemoryAllocation();
        MemoryAllocation(MemoryAllocation&& other) noexcept;
        MemoryAllocation& operator=(MemoryAllocation&& other) noexcept;
        MemoryAllocation(const MemoryAllocation&) = delete;
        MemoryAllocation& operator=(const MemoryAllocation&) = delete;

        // 空のとき（確保していない）は nullptr。
        [[nodiscard]] ID3D12Resource* GetResource() const noexcept;

      private:
        friend class MemoryAllocator;

        explicit MemoryAllocation(D3D12MA::Allocation* raw_allocation) noexcept;

        D3D12MA::Allocation* allocation = nullptr;
    };

    // Device が 1 つ持つ。
    class MemoryAllocator
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<MemoryAllocator>> Create(ID3D12Device& device,
                                                                             IDXGIAdapter1& adapter);

        ~MemoryAllocator();
        MemoryAllocator(const MemoryAllocator&) = delete;
        MemoryAllocator& operator=(const MemoryAllocator&) = delete;

        // heap_type は D3D12_HEAP_TYPE、initial_state は D3D12_RESOURCE_STATES（公開ヘッダに d3d12.h を出さないため整数）。
        // 最適なクリア値を持たないリソースは clear_value に nullptr を渡す。
        [[nodiscard]] Result<MemoryAllocation> CreateResource(const D3D12_RESOURCE_DESC& desc, uint32_t heap_type,
                                                              uint32_t initial_state,
                                                              const D3D12_CLEAR_VALUE* clear_value);

        // 全体を数え直すので重い。テストと終了時のログだけで呼ぶ。
        [[nodiscard]] MemoryStatistics GetStatistics() const;

      private:
        MemoryAllocator() = default;

        D3D12MA::Allocator* allocator = nullptr;
    };
}

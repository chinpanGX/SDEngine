#pragma once

#include <cstdint>
#include <memory>

#include <wrl/client.h>

#include "Core/Result.h"

struct ID3D12Device;
struct ID3D12Resource;
struct ID3D12Heap;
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

    // GetResourceAllocationInfo の結果。Placed Resource を置くときの、メモリの大きさと先頭の揃え（バイト）。
    struct ResourceAllocationInfo
    {
        uint64_t size = 0;
        uint64_t alignment = 1;
    };

    // ヒープのメモリに置けるテクスチャの種類。Resource Heap Tier 1 では種類ごとにヒープを分けるので、確保のときに
    // 決める。Tier 2 でも分けたままにして、基準機の Tier に依存しない形にする（FR-RG-04）。
    enum class HeapContent
    {
        RenderTargetAndDepthTextures,
        NonRenderTargetTextures,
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
        // 確保がのっているヒープ。同じヒープの確保どうしは同じ値になる（配置を比べるのに使う）。ヒープを持たない（コミットされた）確保は
        // nullptr。
        [[nodiscard]] ID3D12Heap* GetHeap() const noexcept;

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

        // heap_type は D3D12_HEAP_TYPE、initial_state は D3D12_RESOURCE_STATES（公開ヘッダに d3d12.h
        // を出さないため整数）。 最適なクリア値を持たないリソースは clear_value に nullptr を渡す。
        [[nodiscard]] Result<MemoryAllocation> CreateResource(const D3D12_RESOURCE_DESC& desc, uint32_t heap_type,
                                                              uint32_t initial_state,
                                                              const D3D12_CLEAR_VALUE* clear_value);

        // リソースを持たない、ヒープのメモリだけを確保する。中に作るテクスチャは CreatePlacedTexture で置く。size は
        // alignment の倍数にする。content と違う種類のテクスチャは置けない。
        [[nodiscard]] Result<MemoryAllocation> AllocateHeapMemory(uint64_t size, uint64_t alignment,
                                                                  HeapContent content);

        // desc のテクスチャを、heap の先頭から offset バイトの所に置く。offset は GetTextureAllocationInfo の alignment
        // の倍数。中身は未定義なので、描画先と深度は、最初に使う前にクリアか破棄で決める。重なる範囲に置いたリソースを
        // 切り替えるときは、CommandList::AliasingBarrier を出す。heap より先に、返したリソースを壊す。
        [[nodiscard]] Result<Microsoft::WRL::ComPtr<ID3D12Resource>> CreatePlacedTexture(
            const MemoryAllocation& heap, uint64_t offset, const D3D12_RESOURCE_DESC& desc, uint32_t initial_state,
            const D3D12_CLEAR_VALUE* clear_value);

        [[nodiscard]] ResourceAllocationInfo GetTextureAllocationInfo(const D3D12_RESOURCE_DESC& desc) const;

        // D3D12MA の本体。D3D12MA のヘッダを読む .cpp（MemoryStats.cpp とテスト）が統計を取るのに使う。
        [[nodiscard]] D3D12MA::Allocator& GetNativeAllocator() noexcept;

        // 全体を数え直すので重い。テストと終了時のログだけで呼ぶ。
        [[nodiscard]] MemoryStatistics GetStatistics() const;

      private:
        MemoryAllocator() = default;

        D3D12MA::Allocator* allocator = nullptr;
        // GetResourceAllocationInfo に使う（Device が持つものと同じ）。
        Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
    };
}

#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Core/Result.h"
#include "RenderGraph/RenderGraphResources.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/MemoryAllocator.h"

struct ID3D12Heap;

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class Texture;
}

namespace SDEngine::RenderGraph
{
    // トランジェントのリソースが置かれた場所（ヒープの中の範囲）。heap は同じヒープなら同じ値。
    struct TransientPlacement
    {
        const ID3D12Heap* heap = nullptr;
        uint64_t offset = 0;
        uint64_t size = 0;
    };

    // グラフの中で作るリソース（トランジェント）の GPU の側。デバイスを持つのはここだけ。
    // 1 つのヒープを確保し、寿命の重ならないリソースを同じ範囲に置く Placed Resource で作る（D-RG-03）。
    // heap と device より先に壊す。壊すときは、GPU が使い終えていること。
    class TransientResourcePool
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<TransientResourcePool>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap);

        ~TransientResourcePool();
        TransientResourcePool(const TransientResourcePool&) = delete;
        TransientResourcePool& operator=(const TransientResourcePool&) = delete;

        // descs と lifetimes（同じ並び）、エイリアスの設定が前のフレームと同じなら作り直さない（D-ENG-37）。違えば、
        // 使っていたヒープとリソースを捨てる列へ移し、作り直す。
        [[nodiscard]] Result<void> Prepare(std::span<const TextureDesc> descs,
                                           std::span<const TransientLifetime> lifetimes);

        // false にすると、すべてのリソースを別の範囲に置く（寿命を無視する）。エイリアスなしの画像との比較に使う。
        // 次の Prepare で作り直す。既定は true。
        void SetAliasingEnabled(bool enabled) noexcept;
        [[nodiscard]] bool IsAliasingEnabled() const noexcept;

        [[nodiscard]] RenderHardwareInterface::Texture& GetTexture(uint32_t index) const;
        [[nodiscard]] RenderHardwareInterface::DescriptorIndex GetSrvIndex(uint32_t index) const;
        // index は、Prepare に渡した descs の添字。テスト用。
        [[nodiscard]] TransientPlacement GetPlacement(uint32_t index) const;

        // index のリソースの範囲が、ほかのリソースの範囲と重なるか。重なるものだけ、最初に使う前に
        // エイリアスのバリアが要る。
        [[nodiscard]] bool SharesMemory(uint32_t index) const;
        // index の範囲と重なり、index より前（寿命が先に終わる）に使うリソースの添字。
        [[nodiscard]] std::span<const uint32_t> GetAliasedPredecessors(uint32_t index) const;

        // トランジェントの大きさの合計 − ヒープの大きさ（エイリアスで減らせた量）。作り直したときに 1 回計算する。
        // GPU メモリ表示（FR-DBG-05）が使う。
        [[nodiscard]] uint64_t GetAliasingSavingsBytes() const noexcept;

        // 今使っているリソースを最後に使うコマンドの、信号の値。捨てるときの解放の待ちに使う。
        // ExecuteAndWait で毎回待つなら、呼ばなくてよい（0 のまま）。
        void SetLastUseFenceValue(uint64_t fence_value) noexcept;
        // GPU が過ぎた信号の値を渡し、使い終えた捨てるリソースを解放する。
        void Collect(uint64_t completed_fence_value);

        [[nodiscard]] uint32_t GetLiveCount() const noexcept;
        // 捨てる列に残っているリソースの数（ヒープは数えない）。
        [[nodiscard]] uint32_t GetRetiredCount() const noexcept;
        // Prepare が実際にリソースを作り直した回数。
        [[nodiscard]] uint32_t GetRebuildCount() const noexcept;

      private:
        struct Entry
        {
            std::unique_ptr<RenderHardwareInterface::Texture> texture;
            TextureDesc desc;
            TransientLifetime lifetime;
            TransientPlacement placement;
            RenderHardwareInterface::DescriptorIndex srv_index = 0;
            bool shares_memory = false;
            std::vector<uint32_t> predecessors;
        };
        // ヒープは、中のリソースより後に壊す（宣言の順の逆に壊れる）。
        struct Generation
        {
            RenderHardwareInterface::MemoryAllocation heap;
            std::vector<Entry> entries;
        };
        struct RetiredGeneration
        {
            Generation generation;
            uint64_t fence_value = 0;
        };

        TransientResourcePool(RenderHardwareInterface::Device& device_in,
                              RenderHardwareInterface::DescriptorHeap& heap_in);

        void RetireLive();
        void FindAliasing();

        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::DescriptorHeap& heap;
        Generation live;
        std::vector<RetiredGeneration> retired;
        bool aliasing_enabled = true;
        bool built_with_aliasing = true;
        uint64_t aliasing_savings_bytes = 0;
        uint64_t last_use_fence_value = 0;
        uint32_t rebuild_count = 0;
    };
}

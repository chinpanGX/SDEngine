#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Core/Result.h"
#include "RenderGraph/RenderGraphResources.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class Texture;
}

namespace SDEngine::RenderGraph
{
    // グラフの中で作るリソース（トランジェント）の GPU の側。デバイスを持つのはここだけ。
    // この要件ではコミットされたリソースで作り、FR-RG-04 でヒープの中の Placed Resource に替える。
    // heap と device より先に壊す。壊すときは、GPU が使い終えていること。
    class TransientResourcePool
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<TransientResourcePool>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap);

        ~TransientResourcePool();
        TransientResourcePool(const TransientResourcePool&) = delete;
        TransientResourcePool& operator=(const TransientResourcePool&) = delete;

        // descs の並びが前のフレームと同じなら作り直さない（D-ENG-37）。違えば、使っていたものを捨てる列へ移し、
        // 作り直す。
        [[nodiscard]] Result<void> Prepare(std::span<const TextureDesc> descs);

        [[nodiscard]] RenderHardwareInterface::Texture& GetTexture(uint32_t index) const;
        [[nodiscard]] RenderHardwareInterface::DescriptorIndex GetSrvIndex(uint32_t index) const;

        // 今使っているリソースを最後に使うコマンドの、信号の値。捨てるときの解放の待ちに使う。
        // ExecuteAndWait で毎回待つなら、呼ばなくてよい（0 のまま）。
        void SetLastUseFenceValue(uint64_t fence_value) noexcept;
        // GPU が過ぎた信号の値を渡し、使い終えた捨てるリソースを解放する。
        void Collect(uint64_t completed_fence_value);

        [[nodiscard]] uint32_t GetLiveCount() const noexcept;
        [[nodiscard]] uint32_t GetRetiredCount() const noexcept;
        // Prepare が実際にリソースを作り直した回数。
        [[nodiscard]] uint32_t GetRebuildCount() const noexcept;

      private:
        struct Entry
        {
            std::unique_ptr<RenderHardwareInterface::Texture> texture;
            TextureDesc desc;
            RenderHardwareInterface::DescriptorIndex srv_index = 0;
        };
        struct RetiredEntry
        {
            Entry entry;
            uint64_t fence_value = 0;
        };

        TransientResourcePool(RenderHardwareInterface::Device& device_in,
                              RenderHardwareInterface::DescriptorHeap& heap_in);

        void RetireLiveEntries();

        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::DescriptorHeap& heap;
        std::vector<Entry> live;
        std::vector<RetiredEntry> retired;
        uint64_t last_use_fence_value = 0;
        uint32_t rebuild_count = 0;
    };
}

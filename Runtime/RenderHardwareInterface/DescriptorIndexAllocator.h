#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "Core/Assert.h"

namespace SDEngine::RenderHardwareInterface
{
    // ヒープの中の位置。シェーダは ResourceDescriptorHeap[index] と SamplerDescriptorHeap[index] で引く（D-ENG-03）。
    using DescriptorIndex = uint32_t;

    // 番号の割り当てと使い回しの計算だけを行う（GPU を使わない。RingAllocator と同じ分け方）。
    // 返した番号は、そのフェンスの値を GPU が過ぎるまで使い回さない。単一スレッドで使う。
    class DescriptorIndexAllocator
    {
      public:
        explicit DescriptorIndexAllocator(uint32_t capacity_count) : capacity(capacity_count)
        {
            Check(capacity_count > 0, "ディスクリプタの番号の数が 0");
            // 定常状態でヒープを確保しないよう、先に場所を取る（D-ENG-37）。
            this->free_indices.reserve(capacity_count);
            this->pending.reserve(capacity_count);
        }

        // 空きが無ければ空を返す。
        [[nodiscard]] std::optional<DescriptorIndex> Allocate()
        {
            if (!this->free_indices.empty())
            {
                const DescriptorIndex index = this->free_indices.back();
                this->free_indices.pop_back();
                return index;
            }
            if (this->next_unused < this->capacity)
            {
                return this->next_unused++;
            }
            return std::nullopt;
        }

        // fence_value は、その番号を使っていた最後のフレームの信号の値。
        void Free(DescriptorIndex index, uint64_t fence_value)
        {
            Check(index < this->next_unused, "割り当てていない番号を返した");
            this->pending.push_back({.index = index, .fence_value = fence_value});
        }

        // 信号の値を GPU が過ぎた番号を、使い回せるようにする。
        void Reclaim(uint64_t completed_fence_value)
        {
            uint32_t kept = 0;
            for (const PendingIndex& entry : this->pending)
            {
                if (entry.fence_value <= completed_fence_value)
                {
                    this->free_indices.push_back(entry.index);
                }
                else
                {
                    this->pending[kept++] = entry;
                }
            }
            this->pending.resize(kept);
        }

        // 割り当て済みで、まだ使い回せない番号の数（返して待っているものを含む）。
        [[nodiscard]] uint32_t GetLiveCount() const noexcept
        {
            return this->next_unused - static_cast<uint32_t>(this->free_indices.size());
        }

        [[nodiscard]] uint32_t GetCapacity() const noexcept
        {
            return this->capacity;
        }

      private:
        struct PendingIndex
        {
            DescriptorIndex index = 0;
            uint64_t fence_value = 0;
        };

        uint32_t capacity = 0;
        // これより小さい番号は、一度は割り当てた。
        uint32_t next_unused = 0;
        std::vector<DescriptorIndex> free_indices;
        std::vector<PendingIndex> pending;
    };
}

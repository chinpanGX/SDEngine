#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "Core/Assert.h"

namespace SDEngine::RenderHardwareInterface
{
    // リングのオフセットの計算だけを行う（GPU を使わない）。
    // フレームごとに、使った範囲を Retire で締め、GPU がそのフレームを終えたら Reclaim で返す。
    // 範囲は締めた順にしか返せない。単一スレッドで使う。
    class RingAllocator
    {
      public:
        // retired_frame_count は、同時に GPU が使うフレームの数。定常状態でヒープを確保しないよう、先に場所を取る（D-ENG-37）。
        explicit RingAllocator(uint64_t capacity_bytes, uint32_t retired_frame_count = 4) : capacity(capacity_bytes)
        {
            Check(capacity_bytes > 0, "リングの大きさが 0");
            this->retired.reserve(retired_frame_count);
        }

        // 空きが足りなければ空を返す。呼び出し側は、返してもらえる範囲があるか GetOldestRetiredFenceValue で確かめる。
        [[nodiscard]] std::optional<uint64_t> Allocate(uint64_t size, uint64_t alignment)
        {
            Check(size > 0, "リングから 0 バイトは取れない");
            Check(alignment > 0 && (alignment & (alignment - 1)) == 0, "揃えが 2 の累乗でない");

            // 何も使っていなければ、前の位置を引きずらず先頭から取る。
            // 使っていない範囲を示す印（Retire の記録）も、先頭に戻したあとは意味を失うので捨てる。
            if (this->used == 0)
            {
                this->retired.clear();
                this->head = 0;
                this->frame_start = 0;
            }

            const uint64_t tail = this->GetTail();
            // head == tail で使用中の範囲があるときは、一周して満杯になっている。
            if (this->head == tail && this->used > 0)
            {
                return std::nullopt;
            }

            const uint64_t aligned = AlignUp(this->head, alignment);
            if (this->head >= tail)
            {
                if (aligned + size <= this->capacity)
                {
                    return this->Commit(aligned, aligned - this->head + size, aligned + size);
                }
                // 終わりに入らないので、終わりの余りを捨てて先頭へ戻る。
                if (size <= tail)
                {
                    return this->Commit(0, this->capacity - this->head + size, size);
                }
                return std::nullopt;
            }
            if (aligned + size <= tail)
            {
                return this->Commit(aligned, aligned - this->head + size, aligned + size);
            }
            return std::nullopt;
        }

        // 今のフレームで取った範囲を締める。frame_fence_value は、そのフレームのあとに出した信号の値。
        void Retire(uint64_t frame_fence_value)
        {
            this->retired.push_back(
                {.fence_value = frame_fence_value, .start = this->frame_start, .used_bytes = this->frame_used});
            this->frame_start = this->head;
            this->frame_used = 0;
        }

        // 信号の値を GPU が過ぎたフレームの範囲を返す。
        void Reclaim(uint64_t completed_fence_value)
        {
            uint32_t reclaimed = 0;
            for (const RetiredFrame& frame : this->retired)
            {
                if (frame.fence_value > completed_fence_value)
                {
                    break;
                }
                this->used -= frame.used_bytes;
                ++reclaimed;
            }
            this->retired.erase(this->retired.begin(), this->retired.begin() + reclaimed);
        }

        // いちばん古い、まだ返してもらっていないフレームの信号の値。無ければ空。
        [[nodiscard]] std::optional<uint64_t> GetOldestRetiredFenceValue() const
        {
            if (this->retired.empty())
            {
                return std::nullopt;
            }
            return this->retired.front().fence_value;
        }

        [[nodiscard]] uint64_t GetCapacity() const noexcept
        {
            return this->capacity;
        }

      private:
        struct RetiredFrame
        {
            uint64_t fence_value = 0;
            uint64_t start = 0;
            uint64_t used_bytes = 0;
        };

        [[nodiscard]] static uint64_t AlignUp(uint64_t value, uint64_t alignment) noexcept
        {
            return (value + alignment - 1) & ~(alignment - 1);
        }

        // 使用中の範囲の先頭。いちばん古いフレームの始まり。
        [[nodiscard]] uint64_t GetTail() const noexcept
        {
            return this->retired.empty() ? this->frame_start : this->retired.front().start;
        }

        std::optional<uint64_t> Commit(uint64_t offset, uint64_t consumed_bytes, uint64_t new_head) noexcept
        {
            this->used += consumed_bytes;
            this->frame_used += consumed_bytes;
            // 終わりちょうどまで使ったら、次は先頭から数える（一周の印を head == tail に統一するため）。
            this->head = new_head == this->capacity ? 0 : new_head;
            return offset;
        }

        uint64_t capacity = 0;
        uint64_t head = 0;
        uint64_t used = 0;
        uint64_t frame_start = 0;
        uint64_t frame_used = 0;
        std::vector<RetiredFrame> retired;
    };
}

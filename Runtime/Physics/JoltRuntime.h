#pragma once

#include <array>
#include <cstdint>

namespace SDEngine::Physics
{
    // Jolt の確保、ログ、assert、型の登録を済ませる。プロセスで 1 回だけ働く。世界を作る前に呼ぶ。
    void InitializeJolt();

    // 1 刻みの中で Jolt が取ってすぐ放す塊を、次の刻みで使い回す。毎刻みのヒープ確保を無くすため。
    // 世界ごとに 1 つ持つ。世界どうしで共有しない。
    class StepAllocationCache
    {
      public:
        StepAllocationCache() = default;
        ~StepAllocationCache();

        StepAllocationCache(const StepAllocationCache&) = delete;
        StepAllocationCache& operator=(const StepAllocationCache&) = delete;

        // size バイトの塊を、先に 2 つ取っておく。刻みの中で同時に使う塊が 2 つまでで、どちらも size
        // 以下なら、最初の刻みからヒープを確保しない。刻みの外で、使い始める前に呼ぶ。
        void Reserve(uint64_t size);

        [[nodiscard]] void* Allocate(uint64_t size);
        // 枠の塊なら、空きに戻して真を返す。枠の塊でなければ、偽を返す。
        [[nodiscard]] bool Free(void* block);
        // 使用中の塊を、放さずに枠から外す。刻みを越えて残る塊は、Jolt の持ち物になるため。
        void DetachUsed();

      private:
        struct Slot
        {
            void* block = nullptr;
            uint64_t size = 0;
            bool is_used = false;
        };

        static constexpr uint32_t SLOT_COUNT = 8;
        static constexpr uint32_t RESERVED_SLOT_COUNT = 2;
        std::array<Slot, SLOT_COUNT> slots;
    };

    // 生きているあいだ、今のスレッドの Jolt の確保を cache に向ける。入れ子にしない。
    class StepAllocationScope
    {
      public:
        explicit StepAllocationScope(StepAllocationCache& cache);
        ~StepAllocationScope();

        StepAllocationScope(const StepAllocationScope&) = delete;
        StepAllocationScope& operator=(const StepAllocationScope&) = delete;

      private:
        StepAllocationCache& cache;
    };
}

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class Device;
    class ReadbackBuffer;
}

namespace SDEngine::RenderPipeline
{
    class SurfaceCache;

    // SCGI のカウンタ（COUNTER_LIVE）を読み戻し、パッチの表の使用数を出す（FR-DBG-11 の Hash Occupancy）。
    // 読み戻しはフレームの数だけ持ち、GPU が書き終えたスロットだけを読むので、待たずに数フレーム遅れの値になる。
    class SurfaceCacheStatistics
    {
      public:
        static constexpr uint32_t COUNTER_COUNT = 16;

        [[nodiscard]] static Result<std::unique_ptr<SurfaceCacheStatistics>> Create(
            RenderHardwareInterface::Device& device, uint32_t frame_count);

        ~SurfaceCacheStatistics();
        SurfaceCacheStatistics(const SurfaceCacheStatistics&) = delete;
        SurfaceCacheStatistics& operator=(const SurfaceCacheStatistics&) = delete;

        // 次に書くスロットに前に積んだ写しを読む。BeginFrame の後（そのスロットの GPU の完了を待った後）に呼ぶ。
        [[nodiscard]] Result<void> Update();
        // カウンタを次のスロットへ写すコマンドを積む。
        void Record(RenderHardwareInterface::CommandList& commands, SurfaceCache& cache);

        [[nodiscard]] uint32_t GetUsedPatches() const noexcept
        {
            return this->used_patches;
        }
        [[nodiscard]] uint32_t GetPatchCapacity() const noexcept
        {
            return this->patch_capacity;
        }
        [[nodiscard]] double GetOccupancy() const noexcept
        {
            return this->patch_capacity == 0 ? 0.0 : static_cast<double>(this->used_patches) / this->patch_capacity;
        }

      private:
        SurfaceCacheStatistics() = default;

        std::vector<std::unique_ptr<RenderHardwareInterface::ReadbackBuffer>> slots;
        std::vector<bool> filled;
        std::array<uint32_t, COUNTER_COUNT> counters{};
        uint32_t next = 0;
        uint32_t used_patches = 0;
        uint32_t patch_capacity = 0;
        uint32_t recorded_capacity = 0;
    };
}

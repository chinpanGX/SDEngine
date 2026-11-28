#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace SDEngine::RenderPipeline
{
    // 環境キューブの面の更新の設定（FR-TOD-03）。1 フレームに作る面の数（1〜6）。
    struct EnvironmentCubeSettings
    {
        uint32_t faces_per_frame = 1;
    };

    // 環境キューブを作る面の選び方（GPU を持たない。FR-TOD-03）。太陽が動いている間は、1 フレームに faces_per_frame
    // 面ずつ作り、6 面そろったフレームに swap を立てる（そのフレームに SH9 とプリフィルタを作り直す）。
    // 止まっていた（idle）あとに太陽が動いたとき、または force_full のときは、全面を 1 フレームで作る
    // （Full。面を分けると、跳んだ時刻の空に追いつくまで古い環境光が残るため）。
    class EnvironmentCubeSchedule
    {
      public:
        struct Step
        {
            std::span<const uint32_t> faces; // このフレームに作る面（空なら何もしない）
            bool swap = false;               // 6 面がそろった。SH9 とプリフィルタを作り直す
        };

        explicit EnvironmentCubeSchedule(EnvironmentCubeSettings settings = {}) noexcept;

        // 返す faces は、次の Advance まで有効（内部の配列を指す。ヒープ確保なし）。
        [[nodiscard]] Step Advance(bool sun_moved, bool force_full = false) noexcept;

      private:
        std::array<uint32_t, 6> faces = {0, 1, 2, 3, 4, 5};
        uint32_t faces_per_frame = 1;
        uint32_t next = 0;
        bool idle = false;
    };
}

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace SDEngine
{
    // 1 フレームの 4 つの段階。この順に回す。FixedUpdate だけは、1 フレームに 0 回以上回す。
    enum class FrameTiming : uint8_t
    {
        Initialization,
        FixedUpdate,
        Simulation,
        Presentation,
    };

    inline constexpr uint32_t FRAME_TIMING_COUNT = 4;

    // 段階の名前。数と並びを FrameTiming と合わせるため、同じ所に置く。
    inline constexpr std::array<std::string_view, FRAME_TIMING_COUNT> FRAME_TIMING_NAMES = {
        "Initialization", "FixedUpdate", "Simulation", "Presentation"};
}

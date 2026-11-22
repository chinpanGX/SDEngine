#pragma once

#include <cstdint>

namespace SDEngine
{
    // 1 フレームの 3 つの段階。この順に回す（D-ECS-06）。
    enum class FrameTiming : uint8_t
    {
        Initialization,
        Simulation,
        Presentation,
    };

    inline constexpr uint32_t FRAME_TIMING_COUNT = 3;
}

#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // 再生の状態。
    enum class PlayState : uint8_t
    {
        Stopped,
        Playing,
        Paused,
    };
}

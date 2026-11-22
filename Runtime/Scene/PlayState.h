#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // 再生の状態（21_通信と同期 3.4 節の表の列）。
    enum class PlayState : uint8_t
    {
        Stopped,
        Playing,
        Paused,
    };
}

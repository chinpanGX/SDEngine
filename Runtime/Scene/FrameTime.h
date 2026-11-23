#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // システムに渡す、そのフレームの時間（FR-TIME-03）。
    struct FrameTime
    {
        // 前のフレームからの経過時間（秒）。Time Scale を掛けたあと。
        float delta_seconds = 0.0f;
        uint64_t frame_index = 0;
    };
}

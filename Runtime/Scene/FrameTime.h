#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // システムに渡す、そのフレームの時間。
    struct FrameTime
    {
        // 前のフレームからの経過時間（秒）。Time Scale を掛けたあと。
        float delta_seconds = 0.0f;
        uint64_t frame_index = 0;
        // Time Scale を掛ける前の経過時間（秒）。Time Scale に関わらず進めるものが使う。
        float unscaled_delta_seconds = 0.0f;
    };
}

#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    struct PanGains
    {
        float left = 1.0f;
        float right = 1.0f;
    };

    // Stereo Pan から、左右の倍率を決める。stereo_pan は -1〜1 に収める。数でない値は 0 として扱う。
    // モノラル（channel_count が 1）は、左右の 2 乗の和がいつも 1。ステレオは、寄せた側と逆の音だけを下げ、
    // 左右の音を混ぜない。
    [[nodiscard]] PanGains ComputePanGains(float stereo_pan, int32_t channel_count);
}

#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // 番号は Unity と同じ。
    enum class ContentFitMode : uint32_t
    {
        Unconstrained = 0,
        MinSize = 1,
        PreferredSize = 2,
    };

    // 自分の Text、Image、Layout Group の大きさに、自分の四角を合わせる。Pivot の位置は動かない。
    struct ContentSizeFitter
    {
        bool enabled = true;
        ContentFitMode horizontal_fit = ContentFitMode::Unconstrained;
        ContentFitMode vertical_fit = ContentFitMode::Unconstrained;
    };
}

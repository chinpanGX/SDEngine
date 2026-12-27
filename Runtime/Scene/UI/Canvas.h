#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // UI を画面に重ねて描く範囲（Unity の Screen Space - Overlay）。四角は画面全体で、自分の Transform と
    // Rect Transform は使わない。Canvas の子孫の Canvas は、外側の Canvas の一部として扱う。
    struct Canvas
    {
        bool enabled = true;
        // 小さい Canvas から先に描く。同じ値は Hierarchy の順。
        int32_t sorting_order = 0;
    };
}

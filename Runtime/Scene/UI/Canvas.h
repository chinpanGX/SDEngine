#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // 値は Unity と同じ。1 は Unity の Screen Space - Camera で、使わないので空ける。
    enum class CanvasRenderMode : int32_t
    {
        ScreenSpaceOverlay = 0,
        WorldSpace = 2,
    };

    // UI を描く範囲。Screen Space - Overlay では、四角は画面全体で、自分の Transform と Rect Transform は使わない。
    // World Space では、Rect Transform の大きさの四角を、Transform の位置、回転、拡大で 3D 空間に置く。
    // Canvas の子孫の Canvas は、外側の Canvas の一部として扱う。render_mode も、根の Canvas の値だけを使う。
    struct Canvas
    {
        bool enabled = true;
        CanvasRenderMode render_mode = CanvasRenderMode::ScreenSpaceOverlay;
        // 小さい Canvas から先に描く。同じ値は Hierarchy の順。
        int32_t sorting_order = 0;
    };
}

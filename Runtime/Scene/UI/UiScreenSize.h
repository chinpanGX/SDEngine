#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // UI を置く画面の大きさ（px）。Game View の描く大きさ、窓のバックバッファ、撮影の出力のどれかが入る。
    struct UiScreenSize
    {
        uint32_t width = 1920;
        uint32_t height = 1080;
        [[nodiscard]] bool operator==(const UiScreenSize&) const = default;
    };
}

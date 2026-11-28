#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // Color Lookup のテクスチャの情報（FR-PP-04）。
    struct LookupTextureInfo
    {
        bool srgb = false;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t mip_count = 0;
    };

    // 2D ストリップの LUT として使えるか。線形（sRGB でない）、mip が 1 段、幅 == 高さ^2（高さは 2 以上）。
    // 圧縮形式は読み込み側が RGBA8 だけを作るので、ここでは調べない。
    [[nodiscard]] bool IsValidLookupTexture(const LookupTextureInfo& info);
}

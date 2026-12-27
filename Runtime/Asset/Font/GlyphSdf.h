#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Asset/Font/FontFace.h"
#include "Core/Math.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // 字を見分ける値。大きさは入れない（1 つの画像を、どの大きさにも使うため）。
    struct GlyphKey
    {
        uint64_t font_id = 0;
        uint32_t glyph_index = 0;
        [[nodiscard]] bool operator==(const GlyphKey&) const = default;
    };

    struct GlyphKeyHash
    {
        [[nodiscard]] size_t operator()(const GlyphKey& key) const noexcept;
    };

    // 輪郭を直線にしたもの。em を 1 とし、Y が上。閉じた点の並びで、最後の点と最初の点もつなぐ。
    struct GlyphOutline
    {
        std::vector<std::vector<Float2>> contours;
    };

    // 輪郭までの距離の画像。
    struct GlyphSdf
    {
        static constexpr uint32_t TEXELS_PER_EM = 48;
        // 輪郭の外に足す余白。表せる距離の上限でもある。
        static constexpr uint32_t SPREAD = TEXELS_PER_EM / 8;
        // 画像の幅と高さの上限。アトラスのマスの大きさでもある。
        static constexpr uint32_t MAX_SIZE = TEXELS_PER_EM + 2 * SPREAD;

        // 形の無い字（空白）は、幅と高さが 0。
        uint32_t width = 0;
        uint32_t height = 0;
        // 上の行から。0.5 が輪郭で、内側が大きい。値 = 0.5 + 距離（テクセル） / (2 * SPREAD)。
        std::vector<uint8_t> pixels;
        // 1 em の画素の数。大きい字では TEXELS_PER_EM より小さい。
        float texels_per_em = 0.0f;
        // 画像の左上の位置。字の基準点からの、em の値。
        Float2 top_left;
    };

    // 字の番号がフォントの外なら E_INVALIDARG。輪郭を取れなければ、その HRESULT。
    [[nodiscard]] Result<GlyphOutline> LoadGlyphOutline(const FontFace& font, uint32_t glyph_index);
    // どのスレッドから呼んでもよい。
    [[nodiscard]] GlyphSdf CreateGlyphSdf(const GlyphOutline& outline);
}

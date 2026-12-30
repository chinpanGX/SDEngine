#pragma once

#include <vector>

#include "Core/Math.h"
#include "RenderPipeline/UI/GlyphAtlas.h"
#include "RenderPipeline/UI/UiDrawList.h"

namespace SDEngine::RenderPipeline
{
    // UI.hlsl が 44 バイトで読む。position は描く大きさの px。
    struct UiVertex
    {
        Float2 position;
        Float2 uv;
        Float4 color;
        // 字だけが使う。アトラスのマスの左上と、画像の大きさ。下位 16 ビットが x と幅、上位が y と高さ。
        // 字のとき、uv は画像の左上からのテクセルの位置。Image では 0 のまま。
        uint32_t cell = 0;
        uint32_t cell_size = 0;
        // Canvas の面からの奥行き（Canvas の px と同じ単位）。World Space の UI だけが使う。画面の UI では 0。
        float depth = 0.0f;
    };
    static_assert(sizeof(UiVertex) == 44, "UI.hlsl は頂点を 44 バイトで読む");

    // item の三角形（3 頂点ずつ）を vertices の終わりに足す。GPU を使わない。
    // texture_size は画像の大きさ（px）。0 なら、画像なしとして扱う（Preserve Aspect と Sliced が効かない）。
    // 幅か高さが 0 以下か有限でない四角、アルファ 0 の色、fill_amount が 0 か NaN の Filled は、何も足さない。
    void AppendUiImage(const UiImageItem& item, Float2 texture_size, std::vector<UiVertex>& vertices);

    // 1 字の四角（6 頂点）を vertices の終わりに足す。item.layout は nullptr でないこと。
    // 四角は、字の基準点から entry の画像の大きさで決める。字の位置は画素に丸めない（回転と拡大で形を保つため）。
    void AppendUiGlyph(const UiTextItem& item, const Asset::PositionedGlyph& glyph, const GlyphAtlasEntry& entry,
                       std::vector<UiVertex>& vertices);
}

#pragma once

#include <vector>

#include "Core/Math.h"

// Screen Space Lens Flare の、読む位置の式の CPU の参照（FR-PP-06）。
// シェーダの式は Runtime/Shaders/PostProcess/ScreenSpaceLensFlare.hlsli。式を変えたら、両方を直す。
namespace SDEngine::Tests
{
    // ScreenSpaceLensFlareReadback.hlsl の Input と同じ並び。
    struct LensFlareGhostValues
    {
        Float2 light_uv;
        float index = 0.0f;
        float starting_position = 1.25f;
        float scale = 1.5f;
        float direction = 1.0f; // +1 は First Flare、-1 は Secondary Flare（反転）
    };
    static_assert(sizeof(LensFlareGhostValues) == 6 * sizeof(float));

    // 読み戻しの出力。フレアの出る uv と、そこからパスが読む元の uv（光の uv に戻るはず）。
    struct LensFlareGhostResult
    {
        Float2 ghost;
        Float2 source;
    };
    static_assert(sizeof(LensFlareGhostResult) == 4 * sizeof(float));

    // index 番目のフレアの倍率。
    [[nodiscard]] float LensFlareSampleScale(float index, float starting_position, float scale);

    // 元の絵で light_uv にある光が、倍率 scale のフレアとして出る uv（負の倍率は反転）。
    [[nodiscard]] Float2 LensFlareGhostPosition(Float2 light_uv, float scale);

    // テストの点: 光の位置 3 つ、フレアの番号 3 つ（Samples の上限）、向き 2 つ。
    [[nodiscard]] std::vector<LensFlareGhostValues> MakeLensFlareGhostTestPoints();
}

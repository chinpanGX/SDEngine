// Screen Space Lens Flare の、読む位置の式（FR-PP-06）。CPU と HLSL が同じ式を使う共通ヘッダ（MToonOutline.h
// と同じ形）。 パス（ScreenSpaceLensFlare.hlsl）と、テストの期待値（ScreenSpaceLensFlareTests.cpp）が読む。 C++ と HLSL
// の両方で通るように、成分ごとに書く。
#ifndef SDENGINE_SCREEN_SPACE_LENS_FLARE_H
#define SDENGINE_SCREEN_SPACE_LENS_FLARE_H

#ifndef __HLSL_VERSION
#include "Shaders/HlslCompat.h"
#define LENS_FLARE_FN inline
#else
#define LENS_FLARE_FN
#endif

// index 番目のフレアの倍率。
LENS_FLARE_FN float LensFlareSampleScale(float index, float starting_position, float scale)
{
    return pow(abs(index + starting_position), scale);
}

// 出力の uv が読む、元の絵の uv。scale が負なら、画面の中心について反転する。
LENS_FLARE_FN float2 LensFlareSourceUv(float2 uv, float scale)
{
    const float magnitude = abs(scale);
    float2 source;
    source.x = (uv.x - 0.5f) / magnitude + 0.5f;
    source.y = (uv.y - 0.5f) / magnitude + 0.5f;
    if (scale < 0.0f)
    {
        source.x = 1.0f - source.x;
        source.y = 1.0f - source.y;
    }
    return source;
}

// 元の絵で light_uv にある光が、フレアとして出る uv（LensFlareSourceUv の逆）。
LENS_FLARE_FN float2 LensFlareGhostPosition(float2 light_uv, float scale)
{
    float2 ghost;
    ghost.x = 0.5f + (light_uv.x - 0.5f) * scale;
    ghost.y = 0.5f + (light_uv.y - 0.5f) * scale;
    return ghost;
}

#ifdef __HLSL_VERSION
// Warped Flare が読む uv（極座標に巻く）。scale は倍率の絶対値。warped_scale は CPU で換算した値。HLSL だけが使う。
float2 LensFlareWarpedUv(float2 uv, float scale, bool invert, float2 warped_scale)
{
    const float range = 1.0 / scale;
    const float2 p = warped_scale * lerp(-range, range, uv);
    const float radius = length(p) / sqrt(2.0);
    const float angle = (p.x == 0.0 && p.y == 0.0) ? 0.0 : atan2(p.x, p.y); // 中心は角度が決まらない
    return float2(1.0 - (angle + 3.14159265) / (2.0 * 3.14159265), invert ? 1.0 - radius : radius);
}
#endif

#endif

// Screen Space Lens Flare の、読む位置の式。CPU と HLSL が同じ式を使う共通ヘッダ（MToonOutline.h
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

// ゴーストと Warped の読む位置は、自前の設計（出典のコードは無い）。
// ゴーストは、元の絵を画面の中心について拡大したもの。負の倍率は、中心について反転した絵になる。

// index 番目のゴーストの倍率。番号が大きいほど、大きく広がる。
// Starting Position と Scale の値の意味を Unity の Screen Space Lens Flare に合わせるため、
// （番号 + Starting Position）の Scale 乗にする。
LENS_FLARE_FN float LensFlareSampleScale(float index, float starting_position, float scale)
{
    return pow(abs(index + starting_position), scale);
}

// 出力の uv が読む、元の絵の uv。scale が負なら、画面の中心について反転する。
LENS_FLARE_FN float2 LensFlareSourceUv(float2 uv, float scale)
{
    // 中心からのずれを倍率で割る。負の倍率で割ると、ずれの向きが逆になる。
    const float shrink = 1.0f / scale;
    float2 source;
    source.x = 0.5f + (uv.x - 0.5f) * shrink;
    source.y = 0.5f + (uv.y - 0.5f) * shrink;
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
// Warped Flare が読む uv。画面を極座標で読み直す: 中心のまわりの角度を u、中心からの距離を v にする。
// scale は倍率の絶対値。warped_scale は CPU で換算した値。HLSL だけが使う。
float2 LensFlareWarpedUv(float2 uv, float scale, bool invert, float2 warped_scale)
{
    const float TWO_PI = 2.0 * 3.14159265;
    const float2 centered = (2.0 * uv - 1.0) / scale * warped_scale;
    // 画面の角（centered が (1, 1)）で 1 になる距離。
    const float ring = length(centered) / sqrt(2.0);
    // 上向きを 0 とした、1 周を 1 とする角度（-0.5 から 0.5）。中心は角度が決まらないので 0 にする。
    const float turn = (centered.x == 0.0 && centered.y == 0.0) ? 0.0 : atan2(centered.x, centered.y) / TWO_PI;
    return float2(0.5 - turn, invert ? 1.0 - ring : ring);
}
#endif

#endif

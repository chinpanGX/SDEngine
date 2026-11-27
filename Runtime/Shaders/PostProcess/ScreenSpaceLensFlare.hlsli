// Screen Space Lens Flare の、読む位置の式（FR-PP-06）。パス（ScreenSpaceLensFlare.hlsl）と、テストの読み戻し
// （ScreenSpaceLensFlareReadback.hlsl）が同じ式を使う。CPU の参照は
// Tests/Runtime.Tests/RenderPipeline/ScreenSpaceLensFlareReference.cpp にある。式を変えたら、両方を直す。
#ifndef SDENGINE_SCREEN_SPACE_LENS_FLARE_HLSLI
#define SDENGINE_SCREEN_SPACE_LENS_FLARE_HLSLI

// index 番目のフレアの倍率。
float LensFlareSampleScale(float index, float starting_position, float scale)
{
    return pow(abs(index + starting_position), scale);
}

// 出力の uv が読む、元の絵の uv。scale が負なら、画面の中心について反転する。
float2 LensFlareSourceUv(float2 uv, float scale)
{
    const float2 source = (uv - 0.5) / abs(scale) + 0.5;
    return scale < 0.0 ? 1.0 - source : source;
}

// 元の絵で light_uv にある光が、フレアとして出る uv（LensFlareSourceUv の逆）。
float2 LensFlareGhostPosition(float2 light_uv, float scale)
{
    return 0.5 + (light_uv - 0.5) * scale;
}

// Warped Flare が読む uv（極座標に巻く）。scale は倍率の絶対値。warped_scale は CPU で換算した値。
float2 LensFlareWarpedUv(float2 uv, float scale, bool invert, float2 warped_scale)
{
    const float range = 1.0 / scale;
    const float2 p = warped_scale * lerp(-range, range, uv);
    const float radius = length(p) / sqrt(2.0);
    const float angle = (p.x == 0.0 && p.y == 0.0) ? 0.0 : atan2(p.x, p.y); // 中心は角度が決まらない
    return float2(1.0 - (angle + 3.14159265) / (2.0 * 3.14159265), invert ? 1.0 - radius : radius);
}

#endif

#ifndef SDENGINE_FXAA_HLSLI
#define SDENGINE_FXAA_HLSLI

// FXAA。NVIDIA FXAA 3.11（Timothy Lottes）の Quality の経路。NVIDIA Falcor 5.2 の
// Source/RenderPasses/Antialiasing/FXAA/FXAA.slang（BSD 3-Clause License）から組み立てた。
#include "Sampling.hlsli"

static const float FXAA_EDGE_THRESHOLD = 0.166;      // 近傍の最大の輝度に対する割合。差がこれより小さい画素は触らない
static const float FXAA_EDGE_THRESHOLD_MIN = 0.0833; // 暗い所の雑音を縁とみなさないための、差の下限
static const float FXAA_SUBPIXEL_QUALITY = 0.75;     // 1 画素より細い模様をぼかす強さ（0 で無効）

// 縁の端を探すときの 1 回ごとの歩幅（画素）。FXAA 3.11 の品質の設定 12。
// 最後の歩幅は色を引かずに進めるだけ（遠い端の位置の見積もり）。
static const uint FXAA_SEARCH_STEP_COUNT = 5;
static const float FXAA_SEARCH_STEPS[FXAA_SEARCH_STEP_COUNT] = {1.0, 1.5, 2.0, 4.0, 12.0};

// 縁を探すための明るさ。FXAA は見た目に近い（線形でない）明るさを前提にするので、平方根でガンマ 2.0 に近づける。
// 入力は 1 を超える HDR のことがあるので、0〜1 に切ってから取る。
float FxaaLuminance(float3 color)
{
    return sqrt(dot(saturate(color), float3(0.2126, 0.7152, 0.0722)));
}

float FxaaLuminanceAt(Texture2D<float4> input, float2 uv)
{
    return FxaaLuminance(SampleBilinear(input, uv).rgb);
}

// uv（0〜1）の画素に FXAA を掛けた色。texel は入力の 1 画素の大きさ（1 / 幅、1 / 高さ）。
// 色そのものは切らずに引く（HDR 出力で 1 を超える値を残す）。
float3 ApplyFxaa(Texture2D<float4> input, float2 uv, float2 texel)
{
    const float3 center = SampleBilinear(input, uv).rgb;
    const float luma_m = FxaaLuminance(center);
    const float luma_n = FxaaLuminanceAt(input, uv + float2(0.0, -texel.y));
    const float luma_s = FxaaLuminanceAt(input, uv + float2(0.0, texel.y));
    const float luma_w = FxaaLuminanceAt(input, uv + float2(-texel.x, 0.0));
    const float luma_e = FxaaLuminanceAt(input, uv + float2(texel.x, 0.0));

    const float luma_max = max(luma_m, max(max(luma_n, luma_s), max(luma_w, luma_e)));
    const float luma_min = min(luma_m, min(min(luma_n, luma_s), min(luma_w, luma_e)));
    const float range = luma_max - luma_min;
    if (range < max(FXAA_EDGE_THRESHOLD_MIN, luma_max * FXAA_EDGE_THRESHOLD))
    {
        return center;
    }

    const float luma_nw = FxaaLuminanceAt(input, uv + float2(-texel.x, -texel.y));
    const float luma_ne = FxaaLuminanceAt(input, uv + float2(texel.x, -texel.y));
    const float luma_sw = FxaaLuminanceAt(input, uv + float2(-texel.x, texel.y));
    const float luma_se = FxaaLuminanceAt(input, uv + float2(texel.x, texel.y));

    // 縦と横の 2 階の差分を 3 列（3 行）で足し、縁が横向きか縦向きかを決める。真ん中の列は 2 倍に数える。
    const float edge_horizontal = abs(luma_nw - 2.0 * luma_w + luma_sw) + 2.0 * abs(luma_n - 2.0 * luma_m + luma_s) +
                                  abs(luma_ne - 2.0 * luma_e + luma_se);
    const float edge_vertical = abs(luma_nw - 2.0 * luma_n + luma_ne) + 2.0 * abs(luma_w - 2.0 * luma_m + luma_e) +
                                abs(luma_sw - 2.0 * luma_s + luma_se);
    const bool is_horizontal = edge_horizontal >= edge_vertical;

    // 縁をまたぐ向きの 2 つの隣のうち、差の大きい側に縁がある。
    const float luma_before = is_horizontal ? luma_n : luma_w;
    const float luma_after = is_horizontal ? luma_s : luma_e;
    const float gradient_before = abs(luma_before - luma_m);
    const float gradient_after = abs(luma_after - luma_m);
    const bool edge_is_before = gradient_before >= gradient_after;
    const float2 across = (is_horizontal ? float2(0.0, texel.y) : float2(texel.x, 0.0)) * (edge_is_before ? -1.0 : 1.0);
    const float2 along = is_horizontal ? float2(texel.x, 0.0) : float2(0.0, texel.y);

    // 縁の上（この画素と隣の境目）の明るさ。端では、ここからの差が大きくなる。
    const float edge_luma = 0.5 * ((edge_is_before ? luma_before : luma_after) + luma_m);
    const float end_threshold = 0.25 * max(gradient_before, gradient_after);
    const float2 edge_uv = uv + 0.5 * across;

    // 縁に沿って両側へ歩き、端までの距離（画素）を測る。
    float distance_negative = 0.0;
    float distance_positive = 0.0;
    float delta_negative = 0.0;
    float delta_positive = 0.0;
    bool done_negative = false;
    bool done_positive = false;
    for (uint i = 0; i < FXAA_SEARCH_STEP_COUNT; ++i)
    {
        distance_negative += done_negative ? 0.0 : FXAA_SEARCH_STEPS[i];
        distance_positive += done_positive ? 0.0 : FXAA_SEARCH_STEPS[i];
        if (i + 1 == FXAA_SEARCH_STEP_COUNT)
        {
            break;
        }
        if (!done_negative)
        {
            delta_negative = FxaaLuminanceAt(input, edge_uv - along * distance_negative) - edge_luma;
            done_negative = abs(delta_negative) >= end_threshold;
        }
        if (!done_positive)
        {
            delta_positive = FxaaLuminanceAt(input, edge_uv + along * distance_positive) - edge_luma;
            done_positive = abs(delta_positive) >= end_threshold;
        }
        if (done_negative && done_positive)
        {
            break;
        }
    }

    // 近いほうの端に向けて、縁の向こうの色を混ぜる。端での明るさの変わり方がこの画素と同じ向きなら、
    // この画素は縁の反対側にあるので、ずらさない。
    const bool nearer_is_negative = distance_negative < distance_positive;
    const float nearer_delta = nearer_is_negative ? delta_negative : delta_positive;
    const bool is_good_span = (nearer_delta < 0.0) != (luma_m < edge_luma);
    const float nearer_distance = min(distance_negative, distance_positive);
    const float edge_offset = is_good_span ? 0.5 - nearer_distance / (distance_negative + distance_positive) : 0.0;

    // 1 画素より細い模様は、3x3 の平均との差が大きいほど強くぼかす。
    const float luma_average =
        (2.0 * (luma_n + luma_s + luma_w + luma_e) + (luma_nw + luma_ne + luma_sw + luma_se)) * (1.0 / 12.0);
    const float contrast = smoothstep(0.0, 1.0, abs(luma_average - luma_m) / range);
    const float subpixel_offset = contrast * contrast * FXAA_SUBPIXEL_QUALITY;

    return SampleBilinear(input, uv + across * max(edge_offset, subpixel_offset)).rgb;
}

#endif

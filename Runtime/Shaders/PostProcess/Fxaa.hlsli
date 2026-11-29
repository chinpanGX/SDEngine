#ifndef SDENGINE_FXAA_HLSLI
#define SDENGINE_FXAA_HLSLI

// FXAA（FR-RND-10）。URP の ApplyFXAA と同じ式と定数:
// https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.universal/Shaders/PostProcessing/Common.hlsl
#include "Sampling.hlsli"

static const float FXAA_SPAN_MAX = 8.0;
static const float FXAA_REDUCE_MUL = 1.0 / 8.0;
static const float FXAA_REDUCE_MIN = 1.0 / 128.0;

// 輝度は、0〜1 に切った値を sRGB に符号化してから Rec. 709 の重みで取る（見た目の明るさの差で縁を探す）。
float FxaaLuminance(float3 color)
{
    const float3 c = saturate(color);
    const float3 srgb = select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055);
    return dot(srgb, float3(0.2126, 0.7152, 0.0722));
}

// uv（0〜1）の画素に FXAA を掛けた色。texel は入力の 1 画素の大きさ（1 / 幅、1 / 高さ）。
// 色そのものは切らずに混ぜる（HDR 出力で 1 を超える値を残す）。
float3 ApplyFxaa(Texture2D<float4> input, float2 uv, float2 texel)
{
    const float3 rgb_nw = SampleBilinear(input, uv + float2(-1.0, -1.0) * texel).rgb;
    const float3 rgb_ne = SampleBilinear(input, uv + float2(1.0, -1.0) * texel).rgb;
    const float3 rgb_sw = SampleBilinear(input, uv + float2(-1.0, 1.0) * texel).rgb;
    const float3 rgb_se = SampleBilinear(input, uv + float2(1.0, 1.0) * texel).rgb;
    const float3 rgb_m = SampleBilinear(input, uv).rgb;

    const float luma_nw = FxaaLuminance(rgb_nw);
    const float luma_ne = FxaaLuminance(rgb_ne);
    const float luma_sw = FxaaLuminance(rgb_sw);
    const float luma_se = FxaaLuminance(rgb_se);
    const float luma_m = FxaaLuminance(rgb_m);

    float2 dir;
    dir.x = -((luma_nw + luma_ne) - (luma_sw + luma_se));
    dir.y = (luma_nw + luma_sw) - (luma_ne + luma_se);

    const float luma_sum = luma_nw + luma_ne + luma_sw + luma_se;
    const float dir_reduce = max(luma_sum * (0.25 * FXAA_REDUCE_MUL), FXAA_REDUCE_MIN);
    const float rcp_dir_min = 1.0 / (min(abs(dir.x), abs(dir.y)) + dir_reduce);
    dir = clamp(dir * rcp_dir_min, -FXAA_SPAN_MAX, FXAA_SPAN_MAX) * texel;

    const float3 rgb_a = 0.5 * (SampleBilinear(input, uv + dir * (1.0 / 3.0 - 0.5)).rgb +
                                SampleBilinear(input, uv + dir * (2.0 / 3.0 - 0.5)).rgb);
    const float3 rgb_b =
        rgb_a * 0.5 + 0.25 * (SampleBilinear(input, uv + dir * -0.5).rgb + SampleBilinear(input, uv + dir * 0.5).rgb);

    const float luma_b = FxaaLuminance(rgb_b);
    const float luma_min = min(luma_m, min(min(luma_nw, luma_ne), min(luma_sw, luma_se)));
    const float luma_max = max(luma_m, max(max(luma_nw, luma_ne), max(luma_sw, luma_se)));
    return (luma_b < luma_min || luma_b > luma_max) ? rgb_a : rgb_b;
}

#endif

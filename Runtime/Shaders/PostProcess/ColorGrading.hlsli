// Color Grading の効果（FR-PP-04）。ColorGradingLut.hlsl の GradeColor が使う。
// 式の出典（URP）: https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.universal/Shaders/PostProcessing/LutBuilderHdr.shader
// の ColorGrade（Split Toning、Channel Mixer、Shadows Midtones Highlights、Lift Gamma Gain、YRGB と HSV のカーブ）。
// SoftLight は https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.core/ShaderLibrary/Color.hlsl 。
// Lift、Gamma、Gain と SMH の準備は ColorGradingParameters.cpp（URP の ColorUtils.cs と同じ）。
// 効果の値は ByteAddressBuffer の語で渡す（ColorGradingParameters.cpp の PackColorGradingEffects と同じ並び）:
//   語 0 フラグ  1-3 Split の shadows  4-6 Split の highlights  7 balance  8-16 Channel Mixer（行が出力）
//   17-19 lift  20-22 inv gamma  23-25 gain  26-28 / 29-31 / 32-34 SMH の shadows / midtones / highlights
//   35-38 SMH の範囲  40 から カーブ 8 行 x 128（master、red、green、blue、hue vs hue、hue vs sat、sat vs sat、lum vs sat）
#ifndef SDENGINE_COLOR_GRADING_HLSLI
#define SDENGINE_COLOR_GRADING_HLSLI

#include "ColorSpace.hlsli"

static const uint FX_CHANNEL_MIXER = 1u << 0;
static const uint FX_LIFT_GAMMA_GAIN = 1u << 1;
static const uint FX_SMH = 1u << 2;
static const uint FX_SPLIT_TONING = 1u << 3;
static const uint FX_HSV_CURVES = 1u << 4;
static const uint FX_YRGB_CURVES = 1u << 5;
static const uint FX_CURVE_BASE_WORD = 40;
static const uint FX_CURVE_WIDTH = 128;
static const float3 FX_LUMA = float3(0.2126729f, 0.7151522f, 0.0721750f);

float3 FxLoad3(ByteAddressBuffer b, uint word)
{
    return asfloat(b.Load3(word * 4));
}

float FxSampleCurve(ByteAddressBuffer b, uint row, float x)
{
    const float p = saturate(x) * (FX_CURVE_WIDTH - 1);
    const uint i0 = (uint)floor(p);
    const uint i1 = min(i0 + 1, FX_CURVE_WIDTH - 1);
    const uint base = FX_CURVE_BASE_WORD + row * FX_CURVE_WIDTH;
    return lerp(asfloat(b.Load((base + i0) * 4)), asfloat(b.Load((base + i1) * 4)), p - (float)i0);
}

float3 FxSoftLight(float3 base, float3 blend)
{
    const float3 r1 = 2.0f * base * blend + base * base * (1.0f - 2.0f * blend);
    const float3 r2 = sqrt(base) * (2.0f * blend - 1.0f) + 2.0f * base * (1.0f - blend);
    const float3 t = step(0.5f, blend);
    return r2 * t + (1.0f - t) * r1;
}

// ガンマ 2.2 の空間で Soft Light を重ねる（URP の ColorGradingSplitToning）。
float3 FxSplitToning(ByteAddressBuffer b, float3 c)
{
    float3 gamma = pow(max(c, 0.0f), 1.0f / 2.2f);
    const float t = saturate(dot(saturate(gamma), FX_LUMA) + asfloat(b.Load(7 * 4)));
    gamma = FxSoftLight(gamma, lerp(0.5f, FxLoad3(b, 1), 1.0f - t));
    gamma = FxSoftLight(gamma, lerp(0.5f, FxLoad3(b, 4), t));
    return pow(max(gamma, 0.0f), 2.2f);
}

// 色を、Channel Mixer、Shadows Midtones Highlights、Lift Gamma Gain の順に変える。
float3 ApplyColorGradingTone(ByteAddressBuffer b, float3 c)
{
    const uint flags = b.Load(0);
    if ((flags & FX_SPLIT_TONING) != 0)
    {
        c = FxSplitToning(b, c);
    }
    if ((flags & FX_CHANNEL_MIXER) != 0)
    {
        c = float3(dot(FxLoad3(b, 8), c), dot(FxLoad3(b, 11), c), dot(FxLoad3(b, 14), c));
    }
    if ((flags & FX_SMH) != 0)
    {
        const float luma = dot(c, FX_LUMA);
        const float4 limits = asfloat(b.Load4(35 * 4));
        const float shadows_weight = 1.0f - smoothstep(limits.x, max(limits.y, limits.x + 1e-5f), luma);
        const float highlights_weight = smoothstep(limits.z, max(limits.w, limits.z + 1e-5f), luma);
        const float midtones_weight = 1.0f - shadows_weight - highlights_weight;
        c = c * FxLoad3(b, 26) * shadows_weight + c * FxLoad3(b, 29) * midtones_weight +
            c * FxLoad3(b, 32) * highlights_weight;
    }
    if ((flags & FX_LIFT_GAMMA_GAIN) != 0)
    {
        c = c * FxLoad3(b, 23) + FxLoad3(b, 17);
        c = sign(c) * pow(abs(c), FxLoad3(b, 20));
    }
    return c;
}

// Hue vs Hue、Hue vs Sat、Sat vs Sat、Lum vs Sat（0.5 が無変化）。
float3 ApplyColorGradingHsvCurves(ByteAddressBuffer b, float3 c)
{
    if ((b.Load(0) & FX_HSV_CURVES) == 0)
    {
        return c;
    }
    const float luma = dot(c, FX_LUMA);
    float3 hsv = RgbToHsv(c);
    hsv.x = frac(hsv.x + FxSampleCurve(b, 4, hsv.x) - 0.5f);
    hsv.y *= FxSampleCurve(b, 5, hsv.x) * 2.0f;
    hsv.y *= FxSampleCurve(b, 6, hsv.y) * 2.0f;
    hsv.y *= FxSampleCurve(b, 7, luma) * 2.0f;
    hsv.y = saturate(hsv.y);
    return HsvToRgb(hsv);
}

// Master と Red、Green、Blue のカーブ。入力を 0 から 1 に収めた点で引き、差だけを足す（1 を超える明るさは残る）。
float3 ApplyColorGradingYrgbCurves(ByteAddressBuffer b, float3 c)
{
    if ((b.Load(0) & FX_YRGB_CURVES) == 0)
    {
        return c;
    }
    const float3 s = saturate(c);
    c += float3(FxSampleCurve(b, 0, s.x), FxSampleCurve(b, 0, s.y), FxSampleCurve(b, 0, s.z)) - s;
    const float3 m = saturate(c);
    c += float3(FxSampleCurve(b, 1, m.x), FxSampleCurve(b, 2, m.y), FxSampleCurve(b, 3, m.z)) - m;
    return c;
}

#endif

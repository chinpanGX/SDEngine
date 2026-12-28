// Color Grading の効果（FR-PP-04）。ColorGradingLut.hlsl の GradeColor が使う。
// 出典。Channel Mixer、HSV のカーブの読み方（0.5 が無変化、1 で彩度が 2 倍）: Unity-Technologies/PostProcessing の
// v1 ブランチ（933df236、MIT License）の ColorGrading.cginc。Soft Light: W3C Compositing and Blending Level 1 の
// soft-light（W3C Software and Document License）。Lift Gamma Gain の本体: OpenColorIO v2.4.2（BSD-3-Clause）の
// ASC CDL の slope、offset、power（負の値の扱いは、このエンジンの形）。Split Toning、Shadows Midtones Highlights、YRGB のカーブの当て方は、このエンジンの設計。
// Lift、Gamma、Gain と Shadows、Midtones、Highlights の値の準備は ColorGradingParameters.cpp。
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
static const float3 REC709_LUMA = float3(0.2126f, 0.7152f, 0.0722f);
// Split Toning を掛けるときの、表示に近い符号のガンマ。
static const float SPLIT_TONING_GAMMA = 2.2f;

float FxLoad1(ByteAddressBuffer effects, uint word)
{
    return asfloat(effects.Load(word * 4));
}

float3 FxLoad3(ByteAddressBuffer effects, uint word)
{
    return asfloat(effects.Load3(word * 4));
}

// 焼いたカーブの行を、線形補間で引く。
float FxSampleCurve(ByteAddressBuffer effects, uint row, float x)
{
    const float position = saturate(x) * (FX_CURVE_WIDTH - 1);
    const uint left = (uint)floor(position);
    const uint right = min(left + 1, FX_CURVE_WIDTH - 1);
    const uint row_word = FX_CURVE_BASE_WORD + row * FX_CURVE_WIDTH;
    return lerp(FxLoad1(effects, row_word + left), FxLoad1(effects, row_word + right), position - (float)left);
}

// backdrop が下の色、source が重ねる色。source が 0.5 なら、何も変わらない。
// W3C の式は、backdrop が 0.25 以下のときに多項式で明るくする。ここでは、全部の範囲で平方根にして、式を簡単にした。
// 多項式の側は平方根より暗く、暗い色に明るい色を重ねたときの効きが弱くなるため。
float3 SoftLightBlend(float3 backdrop, float3 source)
{
    const float3 lightened = sqrt(backdrop);
    return select(source <= 0.5f, backdrop - (1.0f - 2.0f * source) * backdrop * (1.0f - backdrop),
                  backdrop + (2.0f * source - 1.0f) * (lightened - backdrop));
}

// 暗い側に shadows、明るい側に highlights の色を、Soft Light で重ねる。効かせない側の色は、無変化の 0.5 に寄せる。
// balance は、暗い側と明るい側の境目を動かす。
float3 FxSplitToning(ByteAddressBuffer effects, float3 c)
{
    float3 encoded = pow(max(c, 0.0f), 1.0f / SPLIT_TONING_GAMMA);
    const float highlight_weight = saturate(dot(saturate(encoded), REC709_LUMA) + FxLoad1(effects, 7));
    encoded = SoftLightBlend(encoded, lerp(FxLoad3(effects, 1), 0.5f, highlight_weight));
    encoded = SoftLightBlend(encoded, lerp(0.5f, FxLoad3(effects, 4), highlight_weight));
    return pow(max(encoded, 0.0f), SPLIT_TONING_GAMMA);
}

// 輝度で shadows、midtones、highlights の 3 つの領域の重みを作り、領域ごとの色を掛ける。
// shadows と highlights の重みは、それぞれの範囲の滑らかな段で独立に求める。midtones は、1 から両方を引いた残り。
// highlights の範囲が shadows の範囲より暗い側にあると、midtones が負になる。重みの和がいつも 1 になるように、
// 負のまま使う。
float3 FxShadowsMidtonesHighlights(ByteAddressBuffer effects, float3 c)
{
    const float luma = dot(c, REC709_LUMA);
    const float4 range = asfloat(effects.Load4(35 * 4));
    const float in_shadows = 1.0f - smoothstep(range.x, max(range.y, range.x + 1e-5f), luma);
    const float in_highlights = smoothstep(range.z, max(range.w, range.z + 1e-5f), luma);
    const float in_midtones = 1.0f - in_shadows - in_highlights;
    return c * (FxLoad3(effects, 26) * in_shadows + FxLoad3(effects, 29) * in_midtones +
                FxLoad3(effects, 32) * in_highlights);
}

// ASC CDL の slope、offset、power。負の値は、大きさをべき乗して、符号を戻す。
float3 SlopeOffsetPower(float3 c, float3 slope, float3 offset, float3 power)
{
    const float3 v = c * slope + offset;
    return sign(v) * pow(abs(v), power);
}

// 色を、Split Toning、Channel Mixer、Shadows Midtones Highlights、Lift Gamma Gain の順に変える。
float3 ApplyColorGradingTone(ByteAddressBuffer effects, float3 c)
{
    const uint flags = effects.Load(0);
    if ((flags & FX_SPLIT_TONING) != 0)
    {
        c = FxSplitToning(effects, c);
    }
    if ((flags & FX_CHANNEL_MIXER) != 0)
    {
        c = float3(dot(c, FxLoad3(effects, 8)), dot(c, FxLoad3(effects, 11)), dot(c, FxLoad3(effects, 14)));
    }
    if ((flags & FX_SMH) != 0)
    {
        c = FxShadowsMidtonesHighlights(effects, c);
    }
    if ((flags & FX_LIFT_GAMMA_GAIN) != 0)
    {
        // gain が slope、lift が offset、ガンマの逆数が power。
        c = SlopeOffsetPower(c, FxLoad3(effects, 23), FxLoad3(effects, 17), FxLoad3(effects, 20));
    }
    return c;
}

// Hue vs Hue、Hue vs Sat、Sat vs Sat、Lum vs Sat（0.5 が無変化）。上から順に当て、次のカーブは、
// 動かしたあとの色相と彩度で引く。輝度は、この段に入る前の色の値。
float3 ApplyColorGradingHsvCurves(ByteAddressBuffer effects, float3 c)
{
    if ((effects.Load(0) & FX_HSV_CURVES) == 0)
    {
        return c;
    }
    float3 hsv = RgbToHsv(c);
    hsv.x = frac(hsv.x + FxSampleCurve(effects, 4, hsv.x) - 0.5f);
    hsv.y *= FxSampleCurve(effects, 5, hsv.x) * 2.0f;
    hsv.y *= FxSampleCurve(effects, 6, hsv.y) * 2.0f;
    hsv.y *= FxSampleCurve(effects, 7, dot(c, REC709_LUMA)) * 2.0f;
    hsv.y = saturate(hsv.y);
    return HsvToRgb(hsv);
}

// 0 から 1 に収めた点でカーブを引き、動いた分だけを足す。1 を超える明るさは、そのまま残る。
float3 FxRemapByCurves(ByteAddressBuffer effects, float3 c, uint3 rows)
{
    const float3 inside = saturate(c);
    const float3 remapped = float3(FxSampleCurve(effects, rows.x, inside.x), FxSampleCurve(effects, rows.y, inside.y),
                                   FxSampleCurve(effects, rows.z, inside.z));
    return c + remapped - inside;
}

// Master のカーブのあとに、Red、Green、Blue のカーブ。
float3 ApplyColorGradingYrgbCurves(ByteAddressBuffer effects, float3 c)
{
    if ((effects.Load(0) & FX_YRGB_CURVES) == 0)
    {
        return c;
    }
    c = FxRemapByCurves(effects, c, uint3(0, 0, 0));
    return FxRemapByCurves(effects, c, uint3(1, 2, 3));
}

#endif

// Tonemapping のモード（FR-PP-01、D-PP-06）。値は C++ の TonemappingMode と同じ:
// None 0、Neutral 1、ACES 2、AgX 3、PBR Neutral 4。
// ACES（2）だけ、入力が ACEScg（AP1、線形）。ほかは線形 Rec. 709。
// 入力は 0 以上の線形 Rec. 709、出力も線形 Rec. 709 の [0, 1]（None は 0 以上のまま）。
#ifndef SDENGINE_TONEMAPPING_HLSLI
#define SDENGINE_TONEMAPPING_HLSLI

#include "../PbrNeutral.hlsli"

float NeutralCurve(float x)
{
    const float a = 0.2f;
    const float b = 0.29f;
    const float c = 0.24f;
    const float d = 0.272f;
    const float e = 0.02f;
    const float f = 0.3f;
    return (x * (a * x + c * b) + d * e) / (x * (a * x + b) + d * f) - e / f;
}

// URP の Neutral（Hable 系の曲線を、白の点で 1 に正規化する）。
float3 NeutralTonemap(float3 x)
{
    const float white_level = 5.3f;
    const float white_scale = 1.0f / NeutralCurve(white_level);
    return float3(NeutralCurve(x.r * white_scale), NeutralCurve(x.g * white_scale), NeutralCurve(x.b * white_scale)) *
           white_scale;
}

// URP の AcesTonemap（フルでない経路）。出典: Unity Graphics リポジトリの master（URP 6.7 相当。D-SCOPE-03）の
// Packages/com.unity.render-pipelines.core/ShaderLibrary/Color.hlsl の AcesTonemap と ACES.hlsl（RRT の Glow、
// Red modifier、RRT_SAT_FACTOR 0.96、darkSurround_to_dimSurround、ODT_SAT_FACTOR 0.93、AP1_2_XYZ_MAT、
// D60_2_D65_CAT、XYZ_2_REC709_MAT）と、Universal の LutBuilderHdr.shader（ACES の経路は ACEScc でコントラスト、
// ACEScg で続きの処理、ACEScg_to_ACES で AcesTonemap へ）。当てはめ曲線は Stephen Hill（BakingLab/ACES.hlsl）。
// 入力は ACEScg（AP1、線形）。出力は線形 Rec. 709 を [0, 1] に収めたもの（URP は収めない。LUT の契約に合わせた）。
static const float3x3 AP1_TO_AP0 = float3x3(0.6954522414f, 0.1406786965f, 0.1638690622f, 0.0447945634f,
                                            0.8596711185f, 0.0955343182f, -0.0055258826f, 0.0040252103f,
                                            1.0015006723f);
static const float3x3 AP0_TO_AP1 = float3x3(1.4514393161f, -0.2365107469f, -0.2149285693f, -0.0765537733f,
                                            1.1762296998f, -0.0996759265f, 0.0083161484f, -0.0060324498f,
                                            0.9977163014f);
static const float3x3 SRGB_TO_AP0 = float3x3(0.4397010f, 0.3829780f, 0.1773350f, 0.0897923f, 0.8134230f,
                                             0.0967616f, 0.0175440f, 0.1115440f, 0.8707040f);
static const float3x3 AP1_TO_XYZ = float3x3(0.6624541811f, 0.1340042065f, 0.1561876870f, 0.2722287168f,
                                            0.6740817658f, 0.0536895174f, -0.0055746495f, 0.0040607335f,
                                            1.0103391003f);
static const float3x3 XYZ_TO_AP1 = float3x3(1.6410233797f, -0.3248032942f, -0.2364246952f, -0.6636628587f,
                                            1.6153315917f, 0.0167563477f, 0.0117218943f, -0.0082844420f,
                                            0.9883948585f);
static const float3x3 D60_TO_D65 = float3x3(0.98722400f, -0.00611327f, 0.01595330f, -0.00759836f, 1.00186000f,
                                            0.00533002f, 0.00307257f, -0.00509595f, 1.08168000f);
static const float3x3 XYZ_TO_REC709 = float3x3(3.2409699419f, -1.5373831776f, -0.4986107603f, -0.9692436363f,
                                               1.8759675015f, 0.0415550574f, 0.0556300797f, -0.2039769589f,
                                               1.0569715142f);
static const float3 AP1_RGB_TO_Y = float3(0.272229f, 0.674082f, 0.0536895f);
static const float ACESCC_MID_GRAY = 0.4135884f;

float3 LinearToAcescc(float3 aces)
{
    aces = clamp(aces, 0.0f, 65504.0f);
    return select(aces < 0.00003051757f, (log2(0.00001525878f + aces * 0.5f) + 9.72f) / 17.52f,
                  (log2(max(aces, 1e-10f)) + 9.72f) / 17.52f);
}

float3 AcesccToLinear(float3 x)
{
    return select(x < -0.3013698630f, (exp2(x * 17.52f - 9.72f) - exp2(-16.0f)) * 2.0f,
                  exp2(min(x, (log2(65504.0f) + 9.72f) / 17.52f) * 17.52f - 9.72f));
}

float AcesRgbToSaturation(float3 c)
{
    const float tiny = 1e-4f;
    return (max(max(c.r, max(c.g, c.b)), tiny) - max(min(c.r, min(c.g, c.b)), tiny)) /
           max(max(c.r, max(c.g, c.b)), 1e-2f);
}

float AcesRgbToYc(float3 c)
{
    const float chroma = sqrt(max(c.b * (c.b - c.g) + c.g * (c.g - c.r) + c.r * (c.r - c.b), 0.0f));
    return (c.b + c.g + c.r + 1.75f * chroma) / 3.0f;
}

float AcesSigmoidShaper(float x)
{
    const float t = max(1.0f - abs(x / 2.0f), 0.0f);
    return (1.0f + sign(x) * (1.0f - t * t)) / 2.0f;
}

float AcesGlowFwd(float yc, float gain, float mid)
{
    if (yc <= (2.0f / 3.0f) * mid)
    {
        return gain;
    }
    if (yc >= 2.0f * mid)
    {
        return 0.0f;
    }
    return gain * (mid / yc - 0.5f);
}

float AcesRgbToHue(float3 c)
{
    if (c.r == c.g && c.g == c.b)
    {
        return 0.0f;
    }
    float hue = degrees(atan2(sqrt(3.0f) * (c.g - c.b), 2.0f * c.r - c.g - c.b));
    return hue < 0.0f ? hue + 360.0f : hue;
}

float3 AcesDarkToDimSurround(float3 linear_cv)
{
    const float3 xyz = mul(AP1_TO_XYZ, linear_cv);
    const float divisor = max(xyz.x + xyz.y + xyz.z, 1e-4f);
    const float2 xy = xyz.xy / divisor;
    const float y = pow(clamp(xyz.y, 0.0f, 65504.0f), 0.9811f);
    const float m = y / max(xy.y, 1e-4f);
    return mul(XYZ_TO_AP1, float3(xy.x * m, y, (1.0f - xy.x - xy.y) * m));
}

float3 AcesTonemap(float3 acescg_in)
{
    float3 aces = mul(AP1_TO_AP0, acescg_in);

    const float saturation = AcesRgbToSaturation(aces);
    const float s = AcesSigmoidShaper((saturation - 0.4f) / 0.2f);
    aces *= 1.0f + AcesGlowFwd(AcesRgbToYc(aces), 0.05f * s, 0.08f);

    float hue_centered = AcesRgbToHue(aces);
    hue_centered = hue_centered < -180.0f ? hue_centered + 360.0f : (hue_centered > 180.0f ? hue_centered - 360.0f : hue_centered);
    float hue_weight = smoothstep(0.0f, 1.0f, 1.0f - abs(2.0f * hue_centered / 135.0f));
    hue_weight *= hue_weight;
    aces.r += hue_weight * saturation * (0.03f - aces.r) * (1.0f - 0.82f);

    float3 acescg = max(0.0f, mul(AP0_TO_AP1, aces));
    acescg = lerp(dot(acescg, AP1_RGB_TO_Y).xxx, acescg, 0.96f);

    const float a = 0.0245786f;
    const float b = 0.000090537f;
    const float c = 0.983729f;
    const float d = 0.4329510f;
    const float e = 0.238081f;
    const float3 rgb_post = (acescg * (acescg + a) - b) / (acescg * (c * acescg + d) + e);

    float3 linear_cv = AcesDarkToDimSurround(rgb_post);
    linear_cv = lerp(dot(linear_cv, AP1_RGB_TO_Y).xxx, linear_cv, 0.93f);
    return saturate(mul(XYZ_TO_REC709, mul(D60_TO_D65, mul(AP1_TO_XYZ, linear_cv))));
}

// AgX（FR-PP-07、D-PP-08）。出典: Benjamin Wrensch「Minimal AgX Implementation」（iolite のブログ、2023 年 1 月）。
// Troy Sobotka の AgX（base の見た目）の曲線を、6 次の多項式で近似した式。OCIO も ACES 2.0 も使わない。
// 入力は 0 以上の線形 Rec. 709、出力は線形 Rec. 709 の [0, 1]。
static const float3x3 AGX_INSET = float3x3(0.842479062253094f, 0.0784335999999992f, 0.0792237451477643f,
                                           0.0423282422610123f, 0.878468636469772f, 0.0791661274605434f,
                                           0.0423756549057051f, 0.0784336f, 0.879142973793104f);
static const float3x3 AGX_OUTSET = float3x3(1.19687900512017f, -0.0980208811401368f, -0.0990297440797205f,
                                            -0.0528968517574562f, 1.15190312990417f, -0.0989611768448433f,
                                            -0.0529716355144438f, -0.0980434501171241f, 1.15107367264116f);
static const float AGX_MIN_EV = -12.47393f;
static const float AGX_MAX_EV = 4.026069f;

float3 AgxTonemap(float3 color)
{
    // 原色を内側へ寄せてから、log2 の符号（0 〜 1）にする。
    float3 x = mul(AGX_INSET, color);
    x = clamp(log2(max(x, 1e-10f)), AGX_MIN_EV, AGX_MAX_EV);
    x = (x - AGX_MIN_EV) / (AGX_MAX_EV - AGX_MIN_EV);
    // シグモイドの近似。
    const float3 x2 = x * x;
    const float3 x4 = x2 * x2;
    const float3 curve = 15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 +
                         0.1191f * x - 0.00232f;
    // 原色を外側へ戻し、ガンマ 2.2 の表示の値から線形へ。
    return pow(saturate(mul(AGX_OUTSET, curve)), 2.2f);
}

float3 ApplyTonemap(int mode, float3 color)
{
    if (mode == 1)
    {
        return saturate(NeutralTonemap(color));
    }
    if (mode == 2)
    {
        return AcesTonemap(color);
    }
    if (mode == 3)
    {
        return AgxTonemap(color);
    }
    if (mode == 4)
    {
        return PbrNeutralToneMapping(color);
    }
    return color;
}

#endif

// Tonemapping のモード（FR-PP-01、D-PP-06）。値は C++ の TonemappingMode と同じ:
// None 0、Neutral 1、ACES 2、AgX 3、PBR Neutral 4。
// ACES（2）だけ、入力が ACEScg（AP1、線形）。ほかは線形 Rec. 709。
// 入力は 0 以上の線形 Rec. 709、出力も線形 Rec. 709 の [0, 1]（None は 0 以上のまま）。
#ifndef SDENGINE_TONEMAPPING_HLSLI
#define SDENGINE_TONEMAPPING_HLSLI

#include "../PbrNeutral.hlsli"

// Neutral。出典: Unity-Technologies/PostProcessing の v1 ブランチ（933df236、MIT License）の Tonemapping.cginc の
// NeutralCurve と NeutralTonemap。係数は、同じ版の既定の設定（Black In 0.02、White In 10、Black Out 0、
// White Out 10、White Level 5.3、White Clip 10）から求めた値。White Clip は 1 倍になるので、割り算を省いた。
static const float NEUTRAL_A = 0.2f;
static const float NEUTRAL_B = 0.29f;
static const float NEUTRAL_C = 0.24f;
static const float NEUTRAL_D = 0.272f;
static const float NEUTRAL_E = 0.02f;
static const float NEUTRAL_F = 0.3f;
static const float NEUTRAL_WHITE_LEVEL = 5.3f;

float3 NeutralCurve(float3 x)
{
    return (x * (NEUTRAL_A * x + NEUTRAL_C * NEUTRAL_B) + NEUTRAL_D * NEUTRAL_E) /
               (x * (NEUTRAL_A * x + NEUTRAL_B) + NEUTRAL_D * NEUTRAL_F) -
           NEUTRAL_E / NEUTRAL_F;
}

float3 TonemapNeutral(float3 color)
{
    const float white_scale = 1.0f / NeutralCurve(NEUTRAL_WHITE_LEVEL).x;
    return NeutralCurve(max(color, 0.0f) * white_scale) * white_scale;
}

// ACES。部品と定数の出典: ampas/aces-dev の v1.0.3 の CTL（RRT、ODT.Academy.Rec709_100nits_dim、ACESlib の
// Transform_Common、RRT_Common、ODT_Common、Utilities_Color、ACEScsc の ACEScc。A.M.P.A.S. の ACES のライセンス）。
// 行列は、同じ CTL の色度（AP0、AP1、Rec. 709）と、Bradford の白色点の変換から求めた値。
// RRT と ODT のトーンスケール（分割スプライン）は、Stephen Hill の当てはめ式に替えた。出典: TheRealMJP/BakingLab
// （0f66f503、MIT License）の ACES.hlsl の RRTAndODTFit。赤の補正の重みは、3 次の B スプラインの代わりに、
// 上の PostProcessing v1 の Tonemapping.cginc と同じ smoothstep の 2 乗を使う。
// 入力は ACEScg（AP1、線形）。出力は、線形 Rec. 709 を [0, 1] に収めたもの。
// 線形 Rec. 709 から ACES2065-1（AP0）への行列だけは、上の PostProcessing v1 の ACES.cginc の sRGB_2_AP0 の値。
static const float3x3 REC709_TO_AP0 = float3x3(0.4397010f, 0.3829780f, 0.1773350f, 0.0897923f, 0.8134230f,
                                               0.0967616f, 0.0175440f, 0.1115440f, 0.8707040f);
static const float3x3 AP1_TO_AP0 = float3x3(0.6954522414f, 0.1406786965f, 0.1638690622f, 0.0447945634f,
                                            0.8596711185f, 0.0955343182f, -0.0055258826f, 0.0040252103f,
                                            1.0015006723f);
static const float3x3 AP0_TO_AP1 = float3x3(1.4514393161f, -0.2365107469f, -0.2149285693f, -0.0765537734f,
                                            1.1762296998f, -0.0996759264f, 0.0083161484f, -0.0060324498f,
                                            0.9977163014f);
// AP1 から XYZ、D60 から D65、XYZ から Rec. 709 の 3 つを掛け合わせた行列。
static const float3x3 AP1_TO_REC709 = float3x3(1.7050509927f, -0.6217921207f, -0.0832588720f, -0.1302564175f,
                                               1.1408047366f, -0.0105483191f, -0.0240033568f, -0.1289689761f,
                                               1.1529723329f);
// AP1 から XYZ への行列の、Y の行。
static const float3 AP1_LUMA = float3(0.2722287168f, 0.6740817658f, 0.0536895174f);
static const float ACES_HALF_MAX = 65504.0f;
static const float RRT_GLOW_GAIN = 0.05f;
static const float RRT_GLOW_MID = 0.08f;
static const float RRT_RED_SCALE = 0.82f;
static const float RRT_RED_PIVOT = 0.03f;
static const float RRT_RED_WIDTH = 135.0f;
static const float RRT_SAT_FACTOR = 0.96f;
static const float ODT_SAT_FACTOR = 0.93f;
static const float DIM_SURROUND_GAMMA = 0.9811f;

// ACEScc の log の符号の式。
float3 LinToAcescc(float3 value)
{
    const float3 toe = (log2(exp2(-16.0f) + max(value, 0.0f) * 0.5f) + 9.72f) / 17.52f;
    const float3 straight = (log2(max(value, exp2(-15.0f))) + 9.72f) / 17.52f;
    return select(value < exp2(-15.0f), toe, straight);
}

float3 AcesccToLin(float3 acescc)
{
    const float3 power = exp2(acescc * 17.52f - 9.72f);
    return select(acescc < (9.72f - 15.0f) / 17.52f, (power - exp2(-16.0f)) * 2.0f, min(power, ACES_HALF_MAX));
}

float AcesSaturation(float3 rgb)
{
    const float largest = max(rgb.r, max(rgb.g, rgb.b));
    const float smallest = min(rgb.r, min(rgb.g, rgb.b));
    return (max(largest, 1e-10f) - max(smallest, 1e-10f)) / max(largest, 1e-2f);
}

// 輝度の代わりに使う値。彩度が高いほど大きくなる。
float AcesYc(float3 rgb)
{
    // 丸めの誤差で、根号の中がわずかに負になることがある。
    const float chroma =
        sqrt(max(rgb.b * (rgb.b - rgb.g) + rgb.g * (rgb.g - rgb.r) + rgb.r * (rgb.r - rgb.b), 0.0f));
    return (rgb.r + rgb.g + rgb.b + 1.75f * chroma) / 3.0f;
}

// -2 から 2 の間で、0 から 1 へ滑らかに上がる。
float AcesSigmoidShaper(float x)
{
    const float t = max(1.0f - abs(x / 2.0f), 0.0f);
    return (1.0f + sign(x) * (1.0f - t * t)) / 2.0f;
}

float AcesGlowGain(float yc, float gain, float mid)
{
    if (yc <= 2.0f / 3.0f * mid)
    {
        return gain;
    }
    if (yc >= 2.0f * mid)
    {
        return 0.0f;
    }
    return gain * (mid / yc - 0.5f);
}

// 赤の色相（0 度）からの近さ。無彩色は色相が決まらないので、0 にする。
float AcesRedWeight(float3 rgb)
{
    if (rgb.r == rgb.g && rgb.g == rgb.b)
    {
        return 0.0f;
    }
    // atan2 は -180 から 180 度を返すので、赤を中心にした色相になる。
    const float centered_hue = degrees(atan2(sqrt(3.0f) * (rgb.g - rgb.b), 2.0f * rgb.r - rgb.g - rgb.b));
    const float weight = smoothstep(0.0f, 1.0f, 1.0f - abs(2.0f * centered_hue / RRT_RED_WIDTH));
    return weight * weight;
}

float3 AcesRrtOdtFit(float3 v)
{
    return (v * (v + 0.0245786f) - 0.000090537f) / (v * (0.983729f * v + 0.4329510f) + 0.238081f);
}

float3 TonemapAces(float3 acescg)
{
    // RRT: Glow と、赤の補正。
    float3 aces = mul(AP1_TO_AP0, acescg);
    const float saturation = AcesSaturation(aces);
    const float glow_gain = RRT_GLOW_GAIN * AcesSigmoidShaper((saturation - 0.4f) / 0.2f);
    aces *= 1.0f + AcesGlowGain(AcesYc(aces), glow_gain, RRT_GLOW_MID);
    aces.r += AcesRedWeight(aces) * saturation * (RRT_RED_PIVOT - aces.r) * (1.0f - RRT_RED_SCALE);

    // RRT: AP1 に移して、彩度を少し下げる。負の値は、PostProcessing v1 と同じく、行列のあとで 0 に収める。
    float3 rgb = max(mul(AP0_TO_AP1, aces), 0.0f);
    rgb = lerp(dot(rgb, AP1_LUMA), rgb, RRT_SAT_FACTOR);

    rgb = AcesRrtOdtFit(rgb);

    // ODT: 暗い部屋から薄暗い部屋への補正。色度を変えずに Y だけをべき乗するので、AP1 の値を同じ比で掛ければ済む。
    const float luminance = dot(rgb, AP1_LUMA);
    rgb *= luminance > 0.0f ? pow(max(luminance, 1e-10f), DIM_SURROUND_GAMMA - 1.0f) : 0.0f;
    rgb = lerp(dot(rgb, AP1_LUMA), rgb, ODT_SAT_FACTOR);
    return saturate(mul(AP1_TO_REC709, rgb));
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
        return saturate(TonemapNeutral(color));
    }
    if (mode == 2)
    {
        return TonemapAces(color);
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

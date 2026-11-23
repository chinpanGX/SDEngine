// Tonemapping のモード（FR-PP-01、D-PP-06）。値は C++ の TonemappingMode と同じ:
// None 0、Neutral 1、ACES 2、AgX 3（FR-PP-07 まで None と同じ）、PBR Neutral 4。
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

// URP の AcesTonemap（フルでない経路）。sRGB から ACES2065-1 へ、グローとレッドモディファイア、
// ACEScg へ変換して彩度を落とし、RRT と ODT の当てはめ曲線を通して sRGB に戻す。
float AcesRgbToSaturation(float3 c)
{
    const float tiny = 1e-10f;
    return (max(max(c.r, max(c.g, c.b)), tiny) - max(min(c.r, min(c.g, c.b)), tiny)) /
           max(max(c.r, max(c.g, c.b)), 1e-2f);
}

float AcesRgbToYc(float3 c)
{
    const float chroma = sqrt(c.b * (c.b - c.g) + c.g * (c.g - c.r) + c.r * (c.r - c.b));
    return (c.b + c.g + c.r + 1.75f * chroma) / 3.0f;
}

float AcesSigmoidShaper(float x)
{
    const float t = max(1.0f - abs(x / 2.0f), 0.0f);
    return (1.0f + sign(x) * (1.0f - t * t)) / 2.0f;
}

float AcesGlowInv(float yc, float gain, float mid)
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

float3 AcesTonemap(float3 color)
{
    const float3x3 srgb_to_ap0 = float3x3(0.4397010f, 0.3829780f, 0.1773350f, 0.0897923f, 0.8134230f, 0.0967616f,
                                          0.0175440f, 0.1115440f, 0.8707040f);
    const float3x3 ap0_to_ap1 = float3x3(1.4514393161f, -0.2365107469f, -0.2149285693f, -0.0765537733f, 1.1762296998f,
                                         -0.0996759265f, 0.0083161484f, -0.0060324498f, 0.9977163014f);
    const float3x3 ap1_to_srgb = float3x3(1.70505f, -0.62179f, -0.08326f, -0.13026f, 1.14080f, -0.01055f, -0.02400f,
                                          -0.12897f, 1.15297f);
    float3 aces = mul(srgb_to_ap0, color) * 0.6f;

    const float saturation = AcesRgbToSaturation(aces);
    const float s = AcesSigmoidShaper((saturation - 0.4f) / 0.2f);
    aces *= 1.0f + AcesGlowInv(AcesRgbToYc(aces), 0.05f * s, 0.08f);

    float hue_centered = AcesRgbToHue(aces);
    hue_centered = hue_centered < -180.0f ? hue_centered + 360.0f : (hue_centered > 180.0f ? hue_centered - 360.0f : hue_centered);
    const float weight_base = smoothstep(0.0f, 1.0f, 1.0f - abs(2.0f * hue_centered / 135.0f));
    aces.r += weight_base * weight_base * saturation * (0.03f - aces.r) * (1.0f - 0.82f);

    float3 acescg = max(0.0f, mul(ap0_to_ap1, aces));
    const float luma = dot(acescg, float3(0.2722287f, 0.6740818f, 0.0536895f));
    acescg = lerp(luma.xxx, acescg, 0.96f);
    acescg = (acescg * (acescg + 0.0245786f) - 0.000090537f) / (acescg * (0.983729f * acescg + 0.4329510f) + 0.238081f);
    return saturate(mul(ap1_to_srgb, acescg));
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
    if (mode == 4)
    {
        return PbrNeutralToneMapping(color);
    }
    return color;
}

#endif

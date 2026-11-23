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

// ACES の近似（Hill の当てはめ。入力行列、RRT と ODT を合わせた曲線、出力行列）。
float3 AcesTonemap(float3 color)
{
    const float3x3 input_matrix = float3x3(0.59719f, 0.35458f, 0.04823f, 0.07600f, 0.90834f, 0.01566f, 0.02840f,
                                           0.13383f, 0.83777f);
    const float3x3 output_matrix = float3x3(1.60475f, -0.53108f, -0.07367f, -0.10208f, 1.10813f, -0.00605f,
                                            -0.00327f, -0.07276f, 1.07602f);
    float3 v = mul(input_matrix, color);
    v = (v * (v + 0.0245786f) - 0.000090537f) / (v * (0.983729f * v + 0.4329510f) + 0.238081f);
    return saturate(mul(output_matrix, v));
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

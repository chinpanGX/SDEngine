// Khronos PBR Neutral トーンマップ（D-PP-06、FR-RND-02）。FR-PP-01 の Tonemapping でも同じ関数を使う。
//
// 写した元: https://github.com/KhronosGroup/ToneMapping の PBR_Neutral/pbrNeutral.glsl
//   取得日 2026-11-23、そのファイルを最後に変えたコミット f5dc101149fc5c85c0f9852fe2ba438853e8a7d1（2024-03-15）。
// GLSL を HLSL に直しただけで、式と定数は元のとおり。
//
// 入力は 0 以上の線形 Rec. 709、出力も線形 Rec. 709 の [0, 1]。
#ifndef SDENGINE_PBR_NEUTRAL_HLSLI
#define SDENGINE_PBR_NEUTRAL_HLSLI

float3 PbrNeutralToneMapping(float3 color)
{
    const float start_compression = 0.8f - 0.04f;
    const float desaturation = 0.15f;

    const float x = min(color.r, min(color.g, color.b));
    const float offset = x < 0.08f ? x - 6.25f * x * x : 0.04f;
    color -= offset;

    const float peak = max(color.r, max(color.g, color.b));
    if (peak < start_compression)
    {
        return color;
    }

    const float d = 1.0f - start_compression;
    const float new_peak = 1.0f - d * d / (peak + d - start_compression);
    color *= new_peak / peak;

    const float g = 1.0f - 1.0f / (desaturation * (peak - new_peak) + 1.0f);
    return lerp(color, new_peak * float3(1.0f, 1.0f, 1.0f), g);
}

// PbrNeutralToneMapping の逆関数（FR-DBG-09 のトゥーンのデバッグ表示用。値を Tonemap のあとにそのまま出す）。
// 入力は [0, 1] に切る。灰色（Shading、Shadow、GI）は厳密に戻る。色つき（Rim、Emission）は、出力のピークが 0.76 未満なら厳密で、
// それ以上は彩度を落とす項（desaturation）を無視した近似（shortcut: 明るい色つきの値は、少し暗く出る。FR-PP-01 のあとは Tonemap を
// 飛ばす経路に変えて、この関数を消す）。
float3 PbrNeutralInverse(float3 mapped)
{
    const float start_compression = 0.8f - 0.04f;
    const float d = 1.0f - start_compression;

    float3 color = clamp(mapped, 0.0f, 0.999f);
    const float peak = max(color.r, max(color.g, color.b));
    if (peak >= start_compression)
    {
        color *= (d * d / (1.0f - peak) + start_compression - d) / peak;
    }

    const float m = min(color.r, min(color.g, color.b));
    const float x = m < 0.04f ? sqrt(m / 6.25f) : m + 0.04f;
    return color + (x - m);
}

#endif

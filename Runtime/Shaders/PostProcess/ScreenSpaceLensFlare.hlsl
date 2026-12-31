// Screen Space Lens Flare のパス。値の換算は PostProcessEffects.cpp の MakeLensFlarePlan。
// ストリークの段の組み方（しきい値で明るい所を取り出し、向きへ 6 点で伸ばし、3 点でならす）の出典:
// keijiro/KinoStreak（commit d14c7fc、MIT License）の Streak.cginc。重みと、同じ大きさのままくり返す所は自前の設計。
// ゴースト（First、Secondary）と Warped、色収差、ビネットは、自前の設計（出典のコードは無い）。
//   PSStreakPrefilter: Bloom の段から、しきい値より明るい所を取り出す
//   PSStreakDownsample: ストリークの向きへ 6 タップで伸ばす（同じ大きさのまま、くり返す）
//   PSStreakUpsample: ストリークの向きへ 3 タップでならす
//   PSComposition: Bloom の段を、倍率を変えて重ねる（First、Secondary、Warped）。ストリークを足し、Intensity を掛ける
//   PSWrite: Bloom の結果にフレアを足す（Uber は、これを Bloom として読む）
//
// ルート定数: C++ の LensFlareConstants（PostProcessEffects.h）と同じ並び。スカラーだけ。
//   source_index: 読むテクスチャ（Bloom の段、ストリークの 1 つ前、PSWrite では Bloom の結果）
//   second_index: PSComposition ではストリーク（0 なら足さない）、PSWrite ではフレア
#include "Sampling.hlsli"
#include "../Exposure.hlsli"
#include "ScreenSpaceLensFlare.h"

cbuffer LensFlareConstants : register(b0)
{
    uint source_index;
    uint second_index;
    float tint_r;
    float tint_g;
    float tint_b;
    float first_intensity;
    float secondary_intensity;
    float warped_intensity;
    float warped_scale_x;
    float warped_scale_y;
    uint samples;
    float sample_dimmer;
    float vignette;
    float starting_position;
    float scale;
    float streaks_intensity;
    float chromatic_aberration;
    float streaks_threshold;
    float streaks_length;
    float anamorphism_x;
    float anamorphism_y;
    float mip_level;
    float ratio;
    float intensity;
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// source_uv の位置の色を、色収差を付けて読む。
// 赤はそのまま、緑と青は、画面の中心へ向けて 1 段と 2 段ずらす。ずれは、中心からの距離の 3 乗で増える。
// 青のずれは、画面の端（横か縦）で、chromatic_aberration の 2/3（UV）になる。
float3 ReadWithFringe(Texture2D<float4> tex, float2 screen_uv, float2 source_uv)
{
    const float2 from_center = 2.0 * screen_uv - 1.0;
    const float2 channel_step = from_center * (-dot(from_center, from_center) * chromatic_aberration / 3.0);
    return float3(SampleBilinear(tex, source_uv).r, SampleBilinear(tex, source_uv + channel_step).g,
                  SampleBilinear(tex, source_uv + 2.0 * channel_step).b);
}

// 倍率 ghost_scale のゴーストの色（負の倍率は反転）。
float3 Ghost(Texture2D<float4> tex, float2 uv, float ghost_scale)
{
    return ReadWithFringe(tex, uv, LensFlareSourceUv(uv, ghost_scale));
}

// 画面を極座標に巻いた、倍率 ghost_scale の反転したゴーストの色。
float3 WarpedGhost(Texture2D<float4> tex, float2 uv, float ghost_scale)
{
    return ReadWithFringe(tex, uv, LensFlareWarpedUv(uv, ghost_scale, true, float2(warped_scale_x, warped_scale_y)));
}

// ストリークの向きの、1 タップ分のずれ（uv）。くり返しの番号が進むほど、広く取る。
float2 StreakTapStep(Texture2D<float4> tex, float spread)
{
    uint width, height;
    tex.GetDimensions(width, height);
    const float texels = streaks_length * (mip_level + 1.0) / ratio * spread;
    return float2(anamorphism_x, anamorphism_y) * texels / float2(width, height);
}

float4 PSStreakPrefilter(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> bloom = ResourceDescriptorHeap[source_index];
    uint width, height;
    bloom.GetDimensions(width, height);
    // 向きの x と y を入れ替えた先の 2 点を平均する。横と縦のストリークでは、ストリークに直交する向きになる。
    // 斜めでは直交しない。今の見た目を保つため、入れ替えのままにする。
    const float2 swapped_step = float2(anamorphism_y, anamorphism_x) / float2(width, height);
    float3 color = 0.5 * (SampleBilinear(bloom, uv - swapped_step).rgb + SampleBilinear(bloom, uv + swapped_step).rgb);
    // いちばん明るい成分からしきい値を引き、色合いを変えずに暗くする。
    const float brightest = max(color.r, max(color.g, color.b));
    // しきい値は、Uber が露出の比を掛けたあとの明るさで決めた値。Bloom は比を掛ける前の尺度なので、比で割ってから
    // 比べる（Bloom.hlsl の Prefilter と同じ）。このパスは second_index を使わないので、露出のバッファの番号を受け取る。
    float threshold = streaks_threshold;
    if (second_index != 0)
    {
        ByteAddressBuffer exposure = ResourceDescriptorHeap[second_index];
        const float current = asfloat(exposure.Load(EXPOSURE_OFFSET_CURRENT));
        const float used = asfloat(exposure.Load(EXPOSURE_OFFSET_USED));
        threshold *= current > 0.0 && used > 0.0 ? used / current : 1.0;
    }
    color *= max(brightest - threshold, 0.0) / max(brightest, 1e-4);
    return float4(color, 1.0);
}

float4 PSStreakDownsample(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[source_index];
    const float2 tap_step = StreakTapStep(input, 1.0);
    // 奇数の位置の 6 点。中心に近いほど重い三角の重み（3、2、1）にして、先を細くする。
    float3 sum = float3(0.0, 0.0, 0.0);
    [unroll] for (int i = 0; i < 3; ++i)
    {
        const float offset = 2.0 * i + 1.0;
        const float weight = 3.0 - i;
        sum += weight * (SampleBilinear(input, uv - offset * tap_step).rgb +
                         SampleBilinear(input, uv + offset * tap_step).rgb);
    }
    return float4(sum / 12.0, 1.0);
}

float4 PSStreakUpsample(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[source_index];
    const float2 tap_step = StreakTapStep(input, 1.5);
    // 1、2、1 の重みの 3 点で、伸ばしたあとの段をならす。
    const float3 sides = SampleBilinear(input, uv - tap_step).rgb + SampleBilinear(input, uv + tap_step).rgb;
    return float4(0.25 * sides + 0.5 * SampleBilinear(input, uv).rgb, 1.0);
}

float4 PSComposition(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> bloom = ResourceDescriptorHeap[source_index];
    const float3 tint = float3(tint_r, tint_g, tint_b);
    // 画面の端で 1 になる、中心からの距離の 2 乗（横と縦）。
    const float2 from_center = 2.0 * uv - 1.0;
    const float2 edge = saturate(from_center * from_center);

    float3 ghosts = float3(0.0, 0.0, 0.0);
    float3 warped = float3(0.0, 0.0, 0.0);
    for (uint i = 0; i < samples; ++i)
    {
        const float ghost_scale = LensFlareSampleScale(float(i), starting_position, scale);
        // 1 つ目を 0.1 倍にし、あとは Sample Dimmer 倍ずつ暗くする。
        // Unity の Screen Space Lens Flare と同じ Intensity で、同じ明るさにするための値。
        const float dim = 0.1 * pow(abs(sample_dimmer), float(i));
        if (first_intensity > 0.0)
        {
            ghosts += Ghost(bloom, uv, ghost_scale) * (first_intensity * dim);
        }
        if (secondary_intensity > 0.0)
        {
            ghosts += Ghost(bloom, uv, -ghost_scale) * (secondary_intensity * dim);
        }
        if (warped_intensity > 0.0)
        {
            warped += WarpedGhost(bloom, uv, ghost_scale) * (warped_intensity * dim);
        }
    }
    // Vignette Effect で、ゴーストを画面の中ほどで消す。ゴーストは丸く、Warped は横の端だけを残す。
    const float round_edge = edge.x + edge.y;
    const float ghost_mask = lerp(1.0, saturate(round_edge * round_edge), vignette);
    float3 color = (ghosts * ghost_mask + warped * edge.x) * tint;
    if (streaks_intensity > 0.0 && second_index != 0)
    {
        Texture2D<float4> streak = ResourceDescriptorHeap[second_index];
        color += ReadWithFringe(streak, uv, uv) * tint * streaks_intensity;
    }
    return float4(color * intensity, 1.0);
}

float4 PSWrite(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> bloom = ResourceDescriptorHeap[source_index];
    Texture2D<float4> flare = ResourceDescriptorHeap[second_index];
    // Bloom は同じ大きさなので、そのまま読む。フレアは小さいので、双線形で引き伸ばす。
    return float4(bloom.Load(int3(int2(position.xy), 0)).rgb + SampleBilinear(flare, uv).rgb, 1.0);
}

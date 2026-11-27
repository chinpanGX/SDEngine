// Screen Space Lens Flare のパス（FR-PP-06）。URP 17.7.0 の Screen Space Lens Flare に沿った自前の解釈
// （出典は RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h。値の換算は PostProcessEffects.cpp の MakeLensFlarePlan）。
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
#include "ScreenSpaceLensFlare.hlsli"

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

// uv の位置の、倍率 flare_scale のフレアの色。負の倍率は反転、polar は極座標に巻く。
// 色収差は、画面の中心から外へ向けて、色ごとにずらして読む。
float3 SampleFlare(Texture2D<float4> tex, float2 uv, float flare_scale, float flare_intensity, bool polar)
{
    const float2 coords = 2.0 * uv - 1.0;
    const float2 diff = -coords * dot(coords, coords) * chromatic_aberration / 3.0;
    float2 source = LensFlareSourceUv(uv, flare_scale);
    if (polar)
    {
        source = LensFlareWarpedUv(uv, abs(flare_scale), flare_scale < 0.0, float2(warped_scale_x, warped_scale_y));
    }
    float3 color = float3(0.0, 0.0, 0.0);
    color.r = SampleBilinear(tex, source).r;
    color.g = SampleBilinear(tex, source + diff).g;
    color.b = SampleBilinear(tex, source + 2.0 * diff).b;
    return color * float3(tint_r, tint_g, tint_b) * flare_intensity;
}

// ストリークの向きへの、1 タップ分のずれ（uv）。
float2 StreakStep(Texture2D<float4> tex, float stretch)
{
    uint width, height;
    tex.GetDimensions(width, height);
    const float amount = streaks_length * (mip_level + 1.0) / ratio * stretch;
    return float2(anamorphism_x, anamorphism_y) / float2(width, height) * amount;
}

float4 PSStreakPrefilter(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> bloom = ResourceDescriptorHeap[source_index];
    uint width, height;
    bloom.GetDimensions(width, height);
    // ここだけ、向きの x と y を入れ替えて掛ける（URP と同じ）。
    const float2 d = float2(anamorphism_y, anamorphism_x) / float2(width, height);
    float3 color = 0.5 * (SampleBilinear(bloom, uv - d).rgb + SampleBilinear(bloom, uv + d).rgb);
    const float brightness = max(color.r, max(color.g, color.b));
    color *= max(brightness - streaks_threshold, 0.0) / max(brightness, 1e-4);
    return float4(color, 1.0);
}

float4 PSStreakDownsample(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[source_index];
    const float2 d = StreakStep(input, 1.0);
    float3 color = float3(0.0, 0.0, 0.0);
    color += SampleBilinear(input, uv - 5.0 * d).rgb * 1.0;
    color += SampleBilinear(input, uv - 3.0 * d).rgb * 2.0;
    color += SampleBilinear(input, uv - 1.0 * d).rgb * 3.0;
    color += SampleBilinear(input, uv + 1.0 * d).rgb * 3.0;
    color += SampleBilinear(input, uv + 3.0 * d).rgb * 2.0;
    color += SampleBilinear(input, uv + 5.0 * d).rgb * 1.0;
    return float4(color / 12.0, 1.0);
}

float4 PSStreakUpsample(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[source_index];
    const float2 d = StreakStep(input, 1.5);
    float3 color = SampleBilinear(input, uv - d).rgb;
    color += SampleBilinear(input, uv).rgb * 2.0;
    color += SampleBilinear(input, uv + d).rgb;
    return float4(color / 4.0, 1.0);
}

float4 PSComposition(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> bloom = ResourceDescriptorHeap[source_index];
    // 画面の端ほど強くするビネット。First と Secondary は丸い形、Warped は横の端。
    const float2 edge = 2.0 * uv - 1.0;
    const float vignette_x = saturate(edge.x * edge.x);
    const float vignette_y = saturate(edge.y * edge.y);
    const float vignette_sum = vignette_x + vignette_y;
    const float vignette_round = lerp(1.0, saturate(vignette_sum * vignette_sum), vignette);

    float3 regular = float3(0.0, 0.0, 0.0);
    float3 warped = float3(0.0, 0.0, 0.0);
    for (uint i = 0; i < samples; ++i)
    {
        const float flare_scale = LensFlareSampleScale(float(i), starting_position, scale);
        const float dimmer = 0.1 * pow(abs(sample_dimmer), float(i));
        if (secondary_intensity > 0.0)
        {
            regular += SampleFlare(bloom, uv, -flare_scale, secondary_intensity * dimmer, false);
        }
        if (first_intensity > 0.0)
        {
            regular += SampleFlare(bloom, uv, flare_scale, first_intensity * dimmer, false);
        }
        if (warped_intensity > 0.0)
        {
            warped += SampleFlare(bloom, uv, -flare_scale, warped_intensity * dimmer, true);
        }
    }
    float3 color = regular * vignette_round + warped * vignette_x;
    if (streaks_intensity > 0.0 && second_index != 0)
    {
        Texture2D<float4> streak = ResourceDescriptorHeap[second_index];
        color += SampleFlare(streak, uv, 1.0, streaks_intensity, false);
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

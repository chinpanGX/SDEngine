// Bloom のパス（FR-PP-02）。URP の Bloom に沿った自前の解釈（段の数と寸法は PostProcessEffects.cpp の MakeBloomPlan）。
//   PSPrefilter: Scene Color から、しきい値とクランプをかけて最初の縮小の大きさへ縮める
//   PSDownsample: 1 段下の大きさへ縮める（4 タップの双線形）
//   PSUpsample: 下の段を引き伸ばし、同じ大きさの上の段と Scatter で混ぜる（High Quality なら 4 タップのテント）
//
// ルート定数: 0 入力の SRV の番号  1 上の段の SRV の番号（Upsample だけ）  2 threshold  3 clamp  4 scatter
//            5 High Quality（0 か 1）
#include "Sampling.hlsli"

cbuffer BloomConstants : register(b0)
{
    uint input_index;
    uint high_index;
    float threshold;
    float clamp_value;
    float scatter;
    uint high_quality;
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}


float4 PSPrefilter(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    uint width, height;
    input.GetDimensions(width, height);
    const float2 texel = 1.0 / float2(width, height);
    float3 color = 0;
    color += SampleBilinear(input, uv + texel * float2(-1, -1)).rgb;
    color += SampleBilinear(input, uv + texel * float2(1, -1)).rgb;
    color += SampleBilinear(input, uv + texel * float2(-1, 1)).rgb;
    color += SampleBilinear(input, uv + texel * float2(1, 1)).rgb;
    color = min(color * 0.25, clamp_value);
    const float brightness = max(color.r, max(color.g, color.b));
    color *= max(brightness - threshold, 0.0) / max(brightness, 1e-4);
    return float4(color, 1.0);
}

float4 PSDownsample(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    uint width, height;
    input.GetDimensions(width, height);
    const float2 texel = 1.0 / float2(width, height);
    float4 color = 0;
    color += SampleBilinear(input, uv + texel * float2(-1, -1));
    color += SampleBilinear(input, uv + texel * float2(1, -1));
    color += SampleBilinear(input, uv + texel * float2(-1, 1));
    color += SampleBilinear(input, uv + texel * float2(1, 1));
    return float4((color * 0.25).rgb, 1.0);
}

float4 PSUpsample(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> low = ResourceDescriptorHeap[input_index];
    Texture2D<float4> high = ResourceDescriptorHeap[high_index];
    float3 blurred;
    if (high_quality != 0)
    {
        uint width, height;
        low.GetDimensions(width, height);
        const float2 texel = 0.5 / float2(width, height);
        blurred = (SampleBilinear(low, uv + texel * float2(-1, -1)).rgb + SampleBilinear(low, uv + texel * float2(1, -1)).rgb +
                   SampleBilinear(low, uv + texel * float2(-1, 1)).rgb + SampleBilinear(low, uv + texel * float2(1, 1)).rgb) * 0.25;
    }
    else
    {
        blurred = SampleBilinear(low, uv).rgb;
    }
    const float3 above = SampleBilinear(high, uv).rgb;
    return float4(lerp(above, blurred, scatter), 1.0);
}

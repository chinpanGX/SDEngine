// Gaussian の被写界深度。奥だけをぼかす。
// 手順は URP 17.7.0 の Shaders/PostProcessing/GaussianDepthOfField.shader に合わせる: 半分の解像度で色と CoC を
// 作り、横と縦の 5 点のガウスでぼかし、元の解像度で CoC の割合で混ぜる。アルファで CoC を次の段へ渡す。

#include "Sampling.hlsli"

cbuffer DepthOfFieldGaussianConstants : register(b0)
{
    uint source_index;  // 読む色
    uint depth_index;   // Reverse-Z
    uint blur_index;    // Composite が読む、ぼかした色
    uint source_width;  // 読む色の大きさ
    uint source_height;
    float camera_near;
    float camera_far;
    float coc_start;
    float coc_end;
    float max_radius;   // ぼかしの半径の倍率
    uint high_quality;  // 1 なら Composite が双三次で引く
};

static const float GAUSSIAN_OFFSETS[5] = {-3.23076923, -1.38461538, 0.0, 1.38461538, 3.23076923};
static const float GAUSSIAN_WEIGHTS[5] = {0.07027027, 0.31621622, 0.22702703, 0.31621622, 0.07027027};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float LinearEyeDepth(float depth)
{
    return camera_near * camera_far / (camera_near + depth * (camera_far - camera_near));
}

float FarCoc(float depth)
{
    return saturate((LinearEyeDepth(depth) - coc_start) / max(coc_end - coc_start, 1e-4));
}

float4 PrefilterPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    int2 base = int2(position.xy) * 2;
    int2 last = int2(source_width, source_height) - 1;
    float coc = 0.0;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        coc += FarCoc(depth_texture.Load(int3(min(base + int2(i & 1, i >> 1), last), 0)));
    }
    return float4(SampleBilinear(source, uv).rgb, coc * 0.25);
}

float4 Blur(float4 position, float2 uv, float2 direction)
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    float center_coc = source.Load(int3(int2(position.xy), 0)).a;
    float2 offset = direction / float2(source_width, source_height) * center_coc * max_radius;
    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    [unroll] for (int i = 0; i < 5; ++i)
    {
        float4 sample_color = SampleBilinear(source, uv + GAUSSIAN_OFFSETS[i] * offset);
        // CoC の小さい（ピントの合った）画素は弱く混ぜて、手前の物の色が奥のぼけににじむのを抑える。
        float weight = GAUSSIAN_WEIGHTS[i] * max(sample_color.a, 1e-3);
        sum += float4(sample_color.rgb, 1.0) * weight;
    }
    return float4(sum.rgb / sum.a, center_coc);
}

float4 BlurHorizontalPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    return Blur(position, uv, float2(1.0, 0.0));
}

float4 BlurVerticalPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    return Blur(position, uv, float2(0.0, 1.0));
}

float4 CompositePS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    Texture2D<float4> blur = ResourceDescriptorHeap[blur_index];
    int2 pixel = int2(position.xy);
    float4 base_color = source.Load(int3(pixel, 0));
    float coc = FarCoc(depth_texture.Load(int3(pixel, 0)));
    if (coc <= 0.0)
    {
        return base_color;
    }
    float3 far_color = high_quality != 0 ? SampleBicubic(blur, uv).rgb : SampleBilinear(blur, uv).rgb;
    return float4(lerp(base_color.rgb, far_color, coc), base_color.a);
}

// モーションブラー。画素の速度（今の UV - 前の UV）に沿って、両向きに色を集めて平均する。
// 手順は URP 17.7.0 の Shaders/PostProcessing/CameraMotionBlur.shader に合わせる。

#include "Sampling.hlsli"

cbuffer MotionBlurConstants : register(b0)
{
    row_major float4x4 reprojection; // 今のクリップ位置から前のクリップ位置へ（今の逆 VP x 前の VP）
    uint color_index;
    uint depth_index;  // Reverse-Z
    uint motion_index; // 0 ならカメラの動きだけ
    uint width;
    uint height;
    uint iterations;   // 片側に集める点の数
    float intensity;
    float max_velocity; // 速度の長さの上限（UV）
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float InterleavedGradientNoise(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

// カメラの動きだけで決まる速度（深度から前のフレームの位置へ戻す）。
float2 CameraVelocity(float2 uv, float depth)
{
    float4 clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    float4 previous = mul(clip, reprojection);
    if (previous.w <= 1e-6)
    {
        return float2(0.0, 0.0);
    }
    float2 previous_ndc = previous.xy / previous.w;
    float2 previous_uv = float2(previous_ndc.x * 0.5 + 0.5, 0.5 - previous_ndc.y * 0.5);
    return uv - previous_uv;
}

float2 ClampVelocity(float2 velocity, float max_length)
{
    float len = length(velocity);
    return len > 0.0 ? min(len, max_length) * (velocity / len) : float2(0.0, 0.0);
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> color_texture = ResourceDescriptorHeap[color_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    int2 pixel = int2(position.xy);
    float depth = depth_texture.Load(int3(pixel, 0));
    float2 velocity = CameraVelocity(uv, depth);
    if (motion_index != 0 && depth > 0.0)
    {
        // 物体の動きを含む MV。何も描かれていない所（深度 0）はカメラの速度を使う。
        Texture2D<float2> motion_texture = ResourceDescriptorHeap[motion_index];
        velocity = motion_texture.Load(int3(pixel, 0));
    }
    velocity = ClampVelocity(velocity * intensity, max_velocity);

    float random_value = InterleavedGradientNoise(position.xy);
    float inv_sample_count = 1.0 / (iterations * 2.0);
    float3 color = float3(0.0, 0.0, 0.0);
    for (uint i = 0; i < iterations; ++i)
    {
        // 速度の両向きに、ノイズでずらした位置を引く。
        float forward = (i + 0.5) + (random_value - 0.5);
        float backward = (i + 0.5) - (random_value - 0.5);
        color += SampleBilinear(color_texture, uv + forward * inv_sample_count * velocity).rgb;
        color += SampleBilinear(color_texture, uv - backward * inv_sample_count * velocity).rgb;
    }
    return float4(color * inv_sample_count, color_texture.Load(int3(pixel, 0)).a);
}

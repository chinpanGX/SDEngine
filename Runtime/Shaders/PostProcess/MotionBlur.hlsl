// モーションブラー。自前の設計（出典のコードは無い）。
// 画素が 1 フレームで動いた線分（今の UV - 前の UV）を、画素を中心に置く。線分を同じ長さの区間に分け、
// 区間ごとに 1 点ずつ色を引いて平均する。点の位置は、画素ごとのノイズで区間の中をずらし、縞をざらつきに変える。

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

// 画素ごとの、0 から 1 の乱れの値。Jimenez が 2014 年の発表で示した Interleaved Gradient Noise の式。
float PixelNoise(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

float2 UvToNdc(float2 uv)
{
    return float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
}

float2 NdcToUv(float2 ndc)
{
    return float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
}

// 動かない物の速度。今の画素の位置を、前のフレームの画面へ写して差を取る。
float2 StaticSceneVelocity(float2 uv, float device_depth)
{
    float4 previous_clip = mul(float4(UvToNdc(uv), device_depth, 1.0), reprojection);
    // 前のフレームでカメラの後ろにあった点は、画面に写せない。
    if (previous_clip.w <= 1e-6)
    {
        return float2(0.0, 0.0);
    }
    return uv - NdcToUv(previous_clip.xy / previous_clip.w);
}

// 向きを変えずに、長さを limit までに切る。長さが 0 か NaN のときは、動きが無いものとして 0 を返す。
float2 LimitLength(float2 v, float limit)
{
    float len = length(v);
    return len > 0.0 ? v * (min(len, limit) / len) : float2(0.0, 0.0);
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> color_texture = ResourceDescriptorHeap[color_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    int2 pixel = int2(position.xy);
    float device_depth = depth_texture.Load(int3(pixel, 0));

    // 何も描かれていない所（深度 0）は MV が無いので、カメラの動きから求める。
    float2 velocity = StaticSceneVelocity(uv, device_depth);
    if (motion_index != 0 && device_depth > 0.0)
    {
        Texture2D<float2> motion_texture = ResourceDescriptorHeap[motion_index];
        velocity = motion_texture.Load(int3(pixel, 0));
    }
    float2 blur_span = LimitLength(velocity * intensity, max_velocity);

    // 線分を、画素の両側に iterations 個ずつの区間に分ける。
    uint segment_count = iterations * 2;
    float segment_length = 1.0 / segment_count;
    float jitter = PixelNoise(position.xy);
    float3 sum = float3(0.0, 0.0, 0.0);
    for (uint segment = 0; segment < segment_count; ++segment)
    {
        // -0.5 から 0.5 の、線分の上の位置。
        float along = (segment + jitter) * segment_length - 0.5;
        sum += SampleBilinear(color_texture, uv + along * blur_span).rgb;
    }
    return float4(sum * segment_length, color_texture.Load(int3(pixel, 0)).a);
}

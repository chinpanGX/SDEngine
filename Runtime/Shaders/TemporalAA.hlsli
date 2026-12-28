#ifndef SDENGINE_TEMPORAL_AA_HLSLI
#define SDENGINE_TEMPORAL_AA_HLSLI

// TAA の部品。近傍の箱へのクリップは Playdead の temporal（commit 4795aa0、MIT License）の clip_aabb、
// 履歴の双三次は MJP の Tex2DCatmullRom.hlsl（gist c83b8c0、MIT License）から組み立てた。

#include "ColorSpaceYCoCg.hlsli"

// 履歴を引く UV。motion は「今のフレームの UV - 前のフレームの UV」（GBuffer.hlsl の Motion Vectors）。
float2 ComputeHistoryUv(float2 uv, float2 motion)
{
    return uv - motion;
}

// 履歴の色（YCoCg）を、近傍の箱（box_min〜box_max）の中心に向けて箱の表面まで寄せる。箱の中ならそのまま。
// 軸ごとに切る（clamp）と色相が変わるので、中心への線分の上で切る。
float3 ClipHistoryYCoCg(float3 history, float3 box_min, float3 box_max)
{
    // 平らな所では箱の厚みが 0 になるので、0 で割らないための厚み。HDR の値でも桁落ちしない大きさにする
    const float MINIMUM_HALF_SIZE = 1e-5;
    const float3 box_center = 0.5 * (box_max + box_min);
    const float3 box_half_size = 0.5 * (box_max - box_min) + MINIMUM_HALF_SIZE;
    const float3 from_center = history - box_center;
    // 箱を単位の立方体にしたときの、中心からの最大の成分。1 を超えた分だけ外に出ている
    const float3 scaled = abs(from_center / box_half_size);
    const float outside_ratio = max(scaled.x, max(scaled.y, scaled.z));
    return outside_ratio > 1.0 ? box_center + from_center / outside_ratio : history;
}

// 履歴を Catmull-Rom の双三次で引く。端は一番外の画素をくり返す。
// 静的サンプラーが無いので、双線形でまとめずに 4x4 の画素を Load で引く（重みは同じ）。
// 負の重みで色が負にならないよう、rgb は 0 で切る。
float4 SampleHistoryBicubic(Texture2D<float4> history, float2 uv, float2 size)
{
    // 4x4 の [1, 1] の画素の中心と、そこからの端数
    const float2 sample_position = uv * size;
    const float2 inner_center = floor(sample_position - 0.5) + 0.5;
    const float2 f = sample_position - inner_center;

    const float2 weights[4] = {
        f * (-0.5 + f * (1.0 - 0.5 * f)),
        1.0 + f * f * (-2.5 + 1.5 * f),
        f * (0.5 + f * (2.0 - 1.5 * f)),
        f * f * (-0.5 + 0.5 * f),
    };

    const int2 first = int2(floor(inner_center)) - 1;
    const int2 last = int2(size) - 1;
    float4 result = 0.0;
    for (int y = 0; y < 4; ++y)
    {
        for (int x = 0; x < 4; ++x)
        {
            const int2 position = clamp(first + int2(x, y), int2(0, 0), last);
            result += history.Load(int3(position, 0)) * (weights[x].x * weights[y].y);
        }
    }
    return float4(max(result.rgb, 0.0), result.a);
}

#endif

#ifndef SDENGINE_TEMPORAL_AA_HLSLI
#define SDENGINE_TEMPORAL_AA_HLSLI

// TAA の部品。3x3 の最も手前の画素、3x3 の色の箱、箱へのクリップは Playdead の temporal（commit 4795aa0、
// MIT License）の TemporalReprojection.shader、履歴の双三次は MJP の Tex2DCatmullRom.hlsl（gist c83b8c0、MIT License）から組み立てた。

#include "ColorSpaceYCoCg.hlsli"

// 履歴を引く UV。motion は「今のフレームの UV - 前のフレームの UV」（GBuffer.hlsl の Motion Vectors）。
float2 ComputeHistoryUv(float2 uv, float2 motion)
{
    return uv - motion;
}

// 3x3 で最も手前（Reverse-Z なので深度が最大）の画素。物の縁の画素が、手前の物の動きで履歴を引くようにする。
// 同じ深度なら中心を選ぶ（平らな所では、その画素の MV を使う）。
int2 FindClosestPixel3x3(Texture2D<float> depth_texture, int2 pixel, int2 last)
{
    int2 closest = pixel;
    float closest_depth = depth_texture.Load(int3(pixel, 0));
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            const int2 neighbor = clamp(pixel + int2(x, y), int2(0, 0), last);
            const float depth = depth_texture.Load(int3(neighbor, 0));
            if (depth > closest_depth)
            {
                closest_depth = depth;
                closest = neighbor;
            }
        }
    }
    return closest;
}

// 現在の色の 3x3 の最小と最大（YCoCg）。履歴がこの箱の外なら、今は見えていない色とみなす。
void ComputeNeighborhoodBox3x3(Texture2D<float4> color_texture, int2 pixel, int2 last, out float3 box_min,
                               out float3 box_max)
{
    box_min = RgbToYCoCg(color_texture.Load(int3(pixel, 0)).rgb);
    box_max = box_min;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            const int2 neighbor = clamp(pixel + int2(x, y), int2(0, 0), last);
            const float3 neighbor_color = RgbToYCoCg(color_texture.Load(int3(neighbor, 0)).rgb);
            box_min = min(box_min, neighbor_color);
            box_max = max(box_max, neighbor_color);
        }
    }
}

// 履歴の色（YCoCg）を、近傍の箱（box_min〜box_max）の中心に向けて箱の表面まで寄せる。箱の中ならそのまま。
// 軸ごとに切る（clamp）と色相が変わるので、中心への線分の上で切る。
float3 ClipHistoryYCoCg(float3 history, float3 box_min, float3 box_max)
{
    // 平らな所では箱の厚みが 0 になるので、0 で割らないための厚み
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

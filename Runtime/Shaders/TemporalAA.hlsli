#ifndef SDENGINE_TEMPORAL_AA_HLSLI
#define SDENGINE_TEMPORAL_AA_HLSLI

// TAA の部品（FR-RND-06）。引き方は URP 17.7.0 の Shaders/PostProcessing/TemporalAA.hlsl の High に合わせる
// （最も手前の深度の MV、履歴は Catmull-Rom の双三次、YCoCg の近傍の箱へのクリップ）。

#include "ColorSpaceYCoCg.hlsli"

// 履歴を引く UV。motion は「今のフレームの UV - 前のフレームの UV」（GBuffer.hlsl の Motion Vectors）。
float2 ComputeHistoryUv(float2 uv, float2 motion)
{
    return uv - motion;
}

// 履歴の色（YCoCg）を、近傍の箱（box_min〜box_max）の中心に向けて箱の表面まで寄せる。箱の中ならそのまま。
float3 ClipHistoryYCoCg(float3 history, float3 box_min, float3 box_max)
{
    const float SMALLEST_EXTENT = 1e-5; // 0 で割らないため
    float3 center = 0.5 * (box_max + box_min);
    float3 extent = 0.5 * (box_max - box_min) + SMALLEST_EXTENT;
    float3 offset = history - center;
    float3 unit = abs(offset / extent);
    float longest = max(unit.x, max(unit.y, unit.z));
    return longest > 1.0 ? center + offset / longest : history;
}

// Catmull-Rom の重み（t は 0〜1。4 点の合計は 1）。
float4 CatmullRomWeights(float t)
{
    float t2 = t * t;
    float t3 = t2 * t;
    return float4(-0.5 * t3 + t2 - 0.5 * t, 1.5 * t3 - 2.5 * t2 + 1.0, -1.5 * t3 + 2.0 * t2 + 0.5 * t,
                  0.5 * t3 - 0.5 * t2);
}

// 履歴を Catmull-Rom の双三次で引く（4x4 の Load。静的サンプラーが無いため）。端は一番外の画素をくり返す。
// 負の重みで色が負にならないよう、rgb は 0 で切る。
float4 SampleHistoryBicubic(Texture2D<float4> history, float2 uv, float2 size)
{
    float2 texel = uv * size - 0.5;
    float2 base = floor(texel);
    float2 fraction = texel - base;
    float4 weight_x = CatmullRomWeights(fraction.x);
    float4 weight_y = CatmullRomWeights(fraction.y);
    int2 last = int2(size) - 1;
    float4 result = 0.0;
    for (int y = 0; y < 4; ++y)
    {
        for (int x = 0; x < 4; ++x)
        {
            int2 position = clamp(int2(base) + int2(x - 1, y - 1), int2(0, 0), last);
            result += history.Load(int3(position, 0)) * (weight_x[x] * weight_y[y]);
        }
    }
    return float4(max(result.rgb, 0.0), result.a);
}

#endif

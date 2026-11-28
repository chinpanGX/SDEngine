// テスト用（FR-PP-02）。入力の並び（UV、強さ、倍率、中心、Scale）ごとに、GPU で DistortUv を求めて出力に書く。
//
// ルート定数: 0 入力（StructuredBuffer<Input>）の SRV の番号  1 出力（RWStructuredBuffer<float2>）の UAV の番号
//             2 組の数
#include "PostProcess/LensDistortion.hlsli"

struct Input
{
    float2 uv;
    float intensity;
    float x_multiplier;
    float y_multiplier;
    float2 center;
    float scale;
};

cbuffer TestConstants : register(b0)
{
    uint input_index;
    uint output_index;
    uint count;
};

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= count)
    {
        return;
    }
    StructuredBuffer<Input> input = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float2> output = ResourceDescriptorHeap[output_index];
    const Input v = input[id.x];
    output[id.x] = DistortUv(v.uv, v.intensity, float2(v.x_multiplier, v.y_multiplier), v.center, v.scale);
}

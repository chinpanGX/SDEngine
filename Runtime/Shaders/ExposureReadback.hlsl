// テスト用（FR-RND-02）。(絞り N、シャッター速度 t、ISO S) の並びから、GPU で露出係数を求めて出力の並びに書く。
//
// ルート定数: 0 入力（StructuredBuffer<float3>。x が N、y が t、z が S）の SRV の番号
//             1 出力（RWStructuredBuffer<float>）の UAV の番号  2 組の数
#include "Exposure.hlsli"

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
    StructuredBuffer<float3> input = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float> output = ResourceDescriptorHeap[output_index];
    const float3 values = input[id.x];
    output[id.x] = ComputeExposureFromEv100(ComputeEv100(values.x, values.y, values.z));
}

// テスト用（FR-RND-06）。(画素の中心の uv、その画素の Motion Vector) の並びから、TAA と同じ関数で履歴を引く uv を求めて書く。
//
// ルート定数: 0 入力（StructuredBuffer<float4>。xy が uv、zw が Motion Vector）の SRV の番号
//             1 出力（RWStructuredBuffer<float2>）の UAV の番号  2 組の数
#include "TemporalAA.hlsli"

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
    StructuredBuffer<float4> input = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float2> output = ResourceDescriptorHeap[output_index];
    const float4 values = input[id.x];
    output[id.x] = ComputeHistoryUv(values.xy, values.zw);
}

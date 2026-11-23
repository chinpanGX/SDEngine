// テスト用（FR-RND-02）。入力の色の並び（構造化バッファ）を PbrNeutralToneMapping で変えて、出力の並びに書く。
//
// ルート定数: 0 入力（StructuredBuffer<float3>）の SRV の番号  1 出力（RWStructuredBuffer<float3>）の UAV の番号
//             2 色の数
#include "PbrNeutral.hlsli"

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
    RWStructuredBuffer<float3> output = ResourceDescriptorHeap[output_index];
    output[id.x] = PbrNeutralToneMapping(input[id.x]);
}

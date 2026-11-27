// テスト用（FR-TOON-02）。入力の並び（構造化バッファ）に MToonApplyNormalMap() を掛け、結果を出力の並びに書く。
//
// ルート定数: 0 入力（StructuredBuffer<MToonNormalMapInput>）の SRV の番号  1 出力（RWStructuredBuffer<float3>）の
//             UAV の番号  2 要素の数
#include "MToonShading.h"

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
    StructuredBuffer<MToonNormalMapInput> input = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float3> output = ResourceDescriptorHeap[output_index];
    output[id.x] = MToonApplyNormalMap(input[id.x]);
}

// 空気遠近の読み戻し（FR-TOD-04 のテスト用）。画面の UV（xy）と距離（z。km）から、3D LUT を引いた値
// （RGB 散乱光、A 平均透過率）を書く。引き方は、描画と同じ SampleAerialPerspective。
//
// ルート定数: 0 入力（StructuredBuffer<float4>）の SRV  1 出力（RWStructuredBuffer<float4>）の UAV
//             2 空気遠近の LUT の UAV  3 入力の数
#include "AerialPerspectiveCommon.hlsli"

cbuffer ReadbackConstants : register(b0)
{
    uint input_index;
    uint output_index;
    uint lut_index;
    uint count;
};

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= count)
    {
        return;
    }
    StructuredBuffer<float4> inputs = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float4> output = ResourceDescriptorHeap[output_index];
    const float4 input = inputs[id.x];
    output[id.x] = SampleAerialPerspective(lut_index, input.xy, input.z);
}

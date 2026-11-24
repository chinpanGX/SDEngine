// 空の輝度の読み戻し（FR-RND-05 のテスト用）。向き（xyz）から、Sky-View LUT を引いた放射輝度を書く。
//
// ルート定数: 0 パラメータの SRV  1 向きの入力（StructuredBuffer<float4>）の SRV  2 出力（RWStructuredBuffer<float4>）の UAV
//             3 Sky-View（RWStructuredBuffer<float4>）の UAV  4 向きの数
#include "AtmosphereCommon.hlsli"

cbuffer ReadbackConstants : register(b0)
{
    uint params_index;
    uint input_index;
    uint output_index;
    uint sky_view_index;
    uint count;
};

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= count)
    {
        return;
    }
    StructuredBuffer<float4> p = ResourceDescriptorHeap[params_index];
    StructuredBuffer<float4> directions = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float4> output = ResourceDescriptorHeap[output_index];
    RWStructuredBuffer<float4> sky = ResourceDescriptorHeap[sky_view_index];
    const Atmosphere a = LoadAtmosphere(p);
    output[id.x] = float4(SkyViewLookup(sky, a, normalize(directions[id.x].xyz)), 1);
}

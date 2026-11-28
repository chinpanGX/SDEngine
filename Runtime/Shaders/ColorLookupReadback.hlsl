// テスト用（FR-PP-04）。入力（xyz が線形の色、w が Contribution）ごとに、手続きで作ったストリップ（dim = 32）から
// ApplyColorLookup を求めて出力に書く。ストリップの値は Tests の ColorLookupTestStrip と同じ式。
//
// ルート定数: 0 入力（StructuredBuffer<float4>）の SRV の番号  1 出力（RWStructuredBuffer<float4>）の UAV の番号
//             2 組の数
static const uint DIM = 32;

float3 ColorLookupFetch(int2 texel)
{
    const float scale = float(DIM - 1);
    const float r = float(texel.x % DIM) / scale;
    const float b = float(texel.x / DIM) / scale;
    const float g = float(texel.y) / scale;
    return float3(pow(r, 0.8), pow(g, 1.2) * 0.9 + 0.05, b * 0.7 + 0.1 * r);
}

#include "PostProcess/ColorLookup.hlsli"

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
    RWStructuredBuffer<float4> output = ResourceDescriptorHeap[output_index];
    const float4 v = input[id.x];
    output[id.x] = float4(ApplyColorLookup(v.xyz, DIM, v.w), 1.0);
}

// Color Lookup のパス（FR-PP-04）。Uber の出力に、2D ストリップの LUT を sRGB のガンマ空間で引いて、同じ形式へ書く。
//
// ルート定数: 0 入力の SRV  1 LUT の SRV  2 LUT の 1 辺（dim。幅は dim * dim）  3 Contribution（float）
cbuffer ColorLookupConstants : register(b0)
{
    uint input_index;
    uint lookup_index;
    uint lookup_size;
    float contribution;
};

float3 ColorLookupFetch(int2 texel)
{
    Texture2D<float4> lookup = ResourceDescriptorHeap[lookup_index];
    return lookup.Load(int3(texel, 0)).rgb;
}

#include "ColorLookup.hlsli"

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    const float4 source = input.Load(int3(int2(position.xy), 0));
    return float4(ApplyColorLookup(source.rgb, lookup_size, contribution), source.a);
}

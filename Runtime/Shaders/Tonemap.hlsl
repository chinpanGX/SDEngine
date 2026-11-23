// 暫定のトーンマップのパス（FR-RND-02。FR-PP-01 の Tonemapping で置き換える。D-PP-06）。Scene Color（HDR）に固定露出を
// 掛け、PBR Neutral で 0〜1 に変換して出力へ書く。出力が sRGB の形式でないときは、ここで sRGB の符号化をする。
//
// ルート定数: 0 Scene Color の SRV の番号  1 sRGB の符号化をするか（0 か 1）  2 露出係数（float のビット）
#include "PbrNeutral.hlsli"

cbuffer TonemapConstants : register(b0)
{
    uint scene_color_index;
    uint encode_srgb;
    float exposure;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 LinearToSrgb(float3 value)
{
    return select(value <= 0.0031308, value * 12.92, 1.055 * pow(value, 1.0 / 2.4) - 0.055);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> scene_color = ResourceDescriptorHeap[scene_color_index];
    const float3 hdr = scene_color.Load(int3(int2(position.xy), 0)).rgb * exposure;
    const float3 color = saturate(PbrNeutralToneMapping(hdr));
    return float4(encode_srgb != 0 ? LinearToSrgb(color) : color, 1.0);
}

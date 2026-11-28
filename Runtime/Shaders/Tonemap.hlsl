// 暫定のトーンマップのパス（FR-RND-02。FR-PP-01 の Tonemapping で置き換える。D-PP-06）。Scene Color（HDR）に固定露出を
// 掛け、PBR Neutral で 0〜1 に変換して出力へ書く。出力が sRGB の形式でないときは、ここで sRGB の符号化をする。
//
// カメラの背景の色（D-EDT-39）を塗るときは、何も描かれていない画素（深度 0。Reverse-Z）を、露出とトーンマップを
// 通さずに、その色で置き換える。
//
// ルート定数: 0 Scene Color の SRV の番号  1 sRGB の符号化をするか（0 か 1）  2 露出係数（float のビット）
//             3 深度の SRV の番号  4 背景の色を塗るか（0 か 1）  5〜7 背景の色（リニア RGB。float のビット）
#include "PbrNeutral.hlsli"

cbuffer TonemapConstants : register(b0)
{
    uint scene_color_index;
    uint encode_srgb;
    float exposure;
    uint depth_index;
    uint fill_background;
    float3 background_color;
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
    if (fill_background != 0)
    {
        // shortcut: 深度を書かない透明の物体は、後ろに不透明が無い画素で背景の色に上書きされて見えなくなる、
        // FR-PP-01 の Tonemapping で置き換えるときに、背景を透明のパスの前に Scene Color へ書く形に直す。
        Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
        if (depth_texture.Load(int3(int2(position.xy), 0)) <= 0.0)
        {
            return float4(encode_srgb != 0 ? LinearToSrgb(background_color) : background_color, 1.0);
        }
    }
    Texture2D<float4> scene_color = ResourceDescriptorHeap[scene_color_index];
    const float3 hdr = scene_color.Load(int3(int2(position.xy), 0)).rgb * exposure;
    const float3 color = saturate(PbrNeutralToneMapping(hdr));
    return float4(encode_srgb != 0 ? LinearToSrgb(color) : color, 1.0);
}

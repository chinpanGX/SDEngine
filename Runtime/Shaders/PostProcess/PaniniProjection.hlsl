// パニーニ投影。出力の各画素が読む元の画像の位置を、CPU と共有の式で求めて引く。

#include "PaniniProjection.h"
#include "Sampling.hlsli"

cbuffer PaniniProjectionConstants : register(b0)
{
    uint color_index;
    float extent_x;        // 画面の端の位置（z = 1 の平面上）
    float extent_y;
    float crop_scale;      // はみ出しを切る倍率
    float panini_distance; // 投影の距離（0 なら変えない）
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> color_texture = ResourceDescriptorHeap[color_index];
    float2 source_uv = PaniniSourceUv(uv, float2(extent_x, extent_y), crop_scale, panini_distance);
    return SampleBilinear(color_texture, source_uv);
}

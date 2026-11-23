// Uber のパス（FR-PP-01）。Scene Color（HDR）に暫定の露出を掛け、LogC に変えて Color Grading の LUT を引く。
// LUT の出力は、トーンマップまで済んだ 0〜1 の線形の色。出力は Rgba16Float。
//
// ルート定数: 0 Scene Color の SRV の番号  1 LUT（Texture3D）の SRV の番号  2 露出係数（float のビット）
#include "ColorSpace.hlsli"

static const int LUT_SIZE = 32;

cbuffer UberConstants : register(b0)
{
    uint scene_color_index;
    uint lut_index;
    float exposure;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// FR-PP-03 の Exposure ができたら外す。Scene Color に固定の露出係数（カメラの物理値）を掛ける。
float3 ApplyTemporaryExposure(float3 color)
{
    return color * exposure;
}

// 8 タップの手動の三線形。テクセルの中心は整数の位置（LogC の 0 と 1 が最初と最後のテクセル）。
float3 SampleLut(Texture3D<float4> lut, float3 log_color)
{
    const float3 position = saturate(log_color) * (LUT_SIZE - 1);
    const int3 base = int3(floor(position));
    const float3 f = position - float3(base);
    const int3 next = min(base + 1, LUT_SIZE - 1);
    const float3 c000 = lut.Load(int4(base.x, base.y, base.z, 0)).rgb;
    const float3 c100 = lut.Load(int4(next.x, base.y, base.z, 0)).rgb;
    const float3 c010 = lut.Load(int4(base.x, next.y, base.z, 0)).rgb;
    const float3 c110 = lut.Load(int4(next.x, next.y, base.z, 0)).rgb;
    const float3 c001 = lut.Load(int4(base.x, base.y, next.z, 0)).rgb;
    const float3 c101 = lut.Load(int4(next.x, base.y, next.z, 0)).rgb;
    const float3 c011 = lut.Load(int4(base.x, next.y, next.z, 0)).rgb;
    const float3 c111 = lut.Load(int4(next.x, next.y, next.z, 0)).rgb;
    return lerp(lerp(lerp(c000, c100, f.x), lerp(c010, c110, f.x), f.y),
                lerp(lerp(c001, c101, f.x), lerp(c011, c111, f.x), f.y), f.z);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> scene_color = ResourceDescriptorHeap[scene_color_index];
    Texture3D<float4> lut = ResourceDescriptorHeap[lut_index];
    const float3 hdr = ApplyTemporaryExposure(scene_color.Load(int3(int2(position.xy), 0)).rgb);
    return float4(SampleLut(lut, LinearToLogC(max(hdr, 0.0f))), 1.0f);
}

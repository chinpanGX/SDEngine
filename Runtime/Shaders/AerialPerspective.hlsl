// 空気遠近を不透明へ掛ける（FR-TOD-04）。Deferred Lighting のあと、Sky の前に、深度が 0 でない（物体がある）画素へ
// float4(散乱光, 1 - 透過率) を書く。ブレンドは Premultiplied Alpha（ONE、INV_SRC_ALPHA）なので、Scene Color は
// 色 x 透過率 + 散乱光 になる。空の画素（Reverse-Z の深度 0）は書かない。
// 参考: Hillaire 2020 "A Scalable and Production Ready Sky and Atmosphere Rendering Technique"。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2 深度の SRV の番号  3 空気遠近の LUT の UAV の番号
#include "AerialPerspectiveCommon.hlsli"
#include "Exposure.hlsli"

cbuffer AerialPerspectiveConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint depth_index;
    uint lut_index;
};

static const uint FRAME_INVERSE_VIEW_PROJ = 128;
static const uint FRAME_CAMERA = 192;
static const uint FRAME_EXPOSURE = 236;

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    const float depth = depth_texture.Load(int3(int2(position.xy), 0));
    if (depth <= 0.0)
    {
        discard;
    }
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4x4 inverse_view_projection = float4x4(
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 16)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 32)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 48)));
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    // 画素の中心と深度から、ワールドの点を作る。LUT の奥行きは、深度ではなくカメラからの直線距離。
    uint width, height;
    depth_texture.GetDimensions(width, height);
    const float2 uv = position.xy / float2(width, height);
    const float4 world_h = mul(float4(uv * float2(2, -2) + float2(-1, 1), depth, 1.0), inverse_view_projection);
    const float distance_m = distance(world_h.xyz / world_h.w, camera_position);
    const float4 aerial = SampleAerialPerspective(lut_index, uv, distance_m * 0.001);
    // Scene Color はプリエクスポージャ済みなので、足す散乱光にも同じ係数を掛ける（FR-PP-03、D-PP-04）。
    return float4(aerial.rgb * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE)), 1.0 - aerial.a);
}

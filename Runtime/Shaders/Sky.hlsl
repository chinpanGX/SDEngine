// 空のパス。Deferred Lighting のあと、Transparent の前に、深度 0（Reverse-Z で何も描かれていない）の画素へ
// Sky-View LUT を引いた放射輝度と、太陽円盤（見かけの直径 0.53 度）を Scene Color へ書く。それ以外の画素は書かない。
// カメラの背景の色を塗るときは、空の代わりにその色を書く。半透明の段の前なので、半透明の物が背景の上に重なる。
// LUT の式は AtmosphereCommon.hlsli にある（Hillaire 2020 "A Scalable and Production Ready Sky and Atmosphere
// Rendering Technique"）。このファイルの中身（視線の向きの求め方、太陽円盤）は、自前の設計（出典のコードは無い）。
// 太陽円盤の放射輝度は、太陽の照度を円盤の立体角で割った値にする。円盤を積分すると、ライトの照度に戻るため。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2 深度の SRV の番号  3 大気パラメータの SRV の番号
//             4 Sky-View の UAV の番号  5 Transmittance の UAV の番号  6 背景の色を塗るか（0 か 1）
//             7-9 背景の色（リニア RGB）
#include "AtmosphereCommon.hlsli"
#include "Exposure.hlsli"

cbuffer SkyConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint depth_index;
    uint params_index;
    uint sky_view_index;
    uint transmittance_index;
    uint fill_background;
    float background_color_r;
    float background_color_g;
    float background_color_b;
};

static const uint FRAME_INVERSE_VIEW_PROJ = 128;
static const uint FRAME_EXPOSURE = 236;
// 太陽円盤の半角（0.53 度の半分）の cos と、立体角。
static const float SUN_DISC_COS = 0.99998929f;
static const float SUN_DISC_SOLID_ANGLE = 6.7967e-5f;

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    if (depth_texture.Load(int3(int2(position.xy), 0)) > 0.0)
    {
        discard;
    }
    if (fill_background != 0)
    {
        // Scene Color は露出を掛けた値を持つ。掛けずに書くと、表示の明るさが露出で変わらない。
        // アルファの 1 は、この画素に背景が残っている割合。半透明の物が減らし、BackgroundExposure.hlsl が読む。
        return float4(background_color_r, background_color_g, background_color_b, 1.0);
    }
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4x4 inverse_view_projection = float4x4(
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 16)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 32)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 48)));
    // 画素の中心から、遠い側（Reverse-Z の深度 0）の点を作り、近い側（深度 1）との差を向きにする。
    uint width, height;
    depth_texture.GetDimensions(width, height);
    const float2 ndc = (position.xy / float2(width, height)) * float2(2, -2) + float2(-1, 1);
    const float4 far_h = mul(float4(ndc, 0.0, 1.0), inverse_view_projection);
    const float4 near_h = mul(float4(ndc, 1.0, 1.0), inverse_view_projection);
    const float3 dir = normalize(far_h.xyz / far_h.w - near_h.xyz / near_h.w);

    StructuredBuffer<float4> p = ResourceDescriptorHeap[params_index];
    RWStructuredBuffer<float4> sky_view = ResourceDescriptorHeap[sky_view_index];
    RWStructuredBuffer<float4> transmittance = ResourceDescriptorHeap[transmittance_index];
    const Atmosphere a = LoadAtmosphere(p);
    float3 radiance = SkyViewLookup(sky_view, a, dir);
    if (!a.uniform_environment && dot(dir, a.sun_direction) > SUN_DISC_COS)
    {
        const float3 camera = float3(0, a.bottom + a.camera_height, 0);
        radiance += a.sun_color * SunTransmittance(transmittance, a, camera) / SUN_DISC_SOLID_ANGLE;
    }
    return float4(radiance * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE)), 1.0);
}

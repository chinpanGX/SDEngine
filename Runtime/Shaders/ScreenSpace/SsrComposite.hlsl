// SSR の色を Scene Color に加算で合成する。Deferred Lighting は鏡面の環境光（反射プローブと大気のプリフィルタ）を
// 足し終えているので、SSR の当たった分だけ、その環境光を SSR の色に置き換える:
//   加算する値 = 確からしさ x 強さ x (SSR の色 - 鏡面の環境光) x 鏡面の反射率 x 鏡面の遮蔽
// 出力のアルファを 0 にして、ブレンド（src + dst x (1 - a)）を加算にする。
// トゥーンの画素は鏡面の環境光を足していないので、引かずに f0 = 0.04、滑らかさ toon_smoothness の反射率を掛ける。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2 SSR の SRV  3-5 GBuffer0-2 の SRV  6 深度の SRV
//             7 ステンシルの SRV  8 AO の SRV（0xFFFFFFFF なら無し）  9 プリフィルタ  10 DFG  11 反射プローブ
//             12 反射の強さ（環境光）  13 SSR の強さ  14 トゥーンの滑らかさ
#include "../Brdf.hlsli"
#include "../EnvironmentIbl.hlsli"
#include "../Exposure.hlsli"
#include "../GBufferEncoding.hlsli"

cbuffer SsrCompositeConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint ssr_index;
    uint gbuffer0_index;
    uint gbuffer1_index;
    uint gbuffer2_index;
    uint depth_index;
    uint stencil_index;
    uint ao_index;
    uint prefilter_index;
    uint dfg_index;
    uint probe_index;
    float reflection_intensity;
    float reflection_strength;
    float toon_smoothness;
};

static const uint FRAME_INVERSE_VIEW_PROJ = 128;
static const uint FRAME_CAMERA = 192;
static const uint FRAME_EXPOSURE = 236;
static const uint FRAME_SCREEN = 240;

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    const int3 pixel = int3(position.xy, 0);
    Texture2D<float4> ssr_texture = ResourceDescriptorHeap[ssr_index];
    const float4 ssr = ssr_texture.Load(pixel);
    if (ssr.a <= 0.0)
    {
        return 0.0;
    }

    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4x4 inverse_view_projection =
        float4x4(asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ)),
                 asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 16)),
                 asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 32)),
                 asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 48)));
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    const float4 screen = asfloat(ring.Load4(frame_ring_offset + FRAME_SCREEN));
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    const float depth = depth_texture.Load(pixel);
    const float2 ndc = float2(position.x * screen.z * 2.0 - 1.0, 1.0 - position.y * screen.w * 2.0);
    const float4 world = mul(float4(ndc, depth, 1.0), inverse_view_projection);
    const float3 world_position = world.xyz / world.w;
    const float3 view = normalize(camera_position - world_position);

    Texture2D<uint2> stencil_texture = ResourceDescriptorHeap[stencil_index];
    if (stencil_texture.Load(pixel).y != 0)
    {
        // トゥーン。法線は SSR のパスが作ったものを持たないので、視線に向いた面とみなして n・v = 1 で反射率を求める。
        const float2 toon_dfg = SampleDfg(dfg_index, 1.0 - toon_smoothness, 1.0);
        const float3 toon_f0 = float3(0.04, 0.04, 0.04);
        const float3 toon_reflectance = (toon_f0 * toon_dfg.x + toon_dfg.y) * MultiScatterCompensation(toon_f0, toon_dfg);
        return float4(ssr.a * reflection_strength * ssr.rgb * toon_reflectance, 0.0);
    }

    Texture2D<float4> gbuffer0 = ResourceDescriptorHeap[gbuffer0_index];
    Texture2D<float4> gbuffer1 = ResourceDescriptorHeap[gbuffer1_index];
    Texture2D<float4> gbuffer2 = ResourceDescriptorHeap[gbuffer2_index];
    const float3 albedo = gbuffer0.Load(pixel).rgb;
    const float4 g1 = gbuffer1.Load(pixel);
    const float4 g2 = gbuffer2.Load(pixel);
    float screen_space_ao = 1.0;
    if (ao_index != 0xFFFFFFFF)
    {
        Texture2D<float> ao_texture = ResourceDescriptorHeap[ao_index];
        screen_space_ao = ao_texture.Load(pixel);
    }
    const float occlusion = g1.a * screen_space_ao;
    const float3 normal = DecodeNormalOct24(g2.rgb);
    const float perceptual_roughness = 1.0 - g2.a;
    const float roughness = max(perceptual_roughness * perceptual_roughness, MIN_ROUGHNESS);
    const float n_dot_v = max(dot(normal, view), 1e-4);
    const float3 f0 = lerp(float3(0.04, 0.04, 0.04), albedo, g1.r);

    // Deferred Lighting と同じ式で、足した鏡面の環境光を求める。
    const float2 dfg = SampleDfg(dfg_index, perceptual_roughness, n_dot_v);
    const float3 specular_reflectance = (f0 * dfg.x + dfg.y) * MultiScatterCompensation(f0, dfg);
    const float3 reflection = reflect(-view, normal);
    // Scene Color と SSR の色は露出の係数が掛かっているので、引く環境光にも同じ係数を掛ける。
    const float3 environment =
        SampleIblSpecularProbes(probe_index, prefilter_index, world_position, reflection, perceptual_roughness) *
        reflection_intensity * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE));
    const float3 delta = ssr.a * reflection_strength * (ssr.rgb - environment) * specular_reflectance *
                         SpecularOcclusion(n_dot_v, occlusion, roughness);
    return float4(delta, 0.0);
}

// パス 8: Deferred Lighting（D-RND-01）。フルスクリーンで GBuffer を読み、Scene Color（HDR）に書く。
// Directional ライトの直接光と、Point と Spot の直接光（クラスタのライトリスト。ClusteredLighting.hlsli）、IBL のスタブの環境光
// （LightingStubs.hlsli）を足す。影は Shadows.hlsli（FR-RND-04）。SCGI があれば、拡散の環境光を SCGI の放射照度で置き換える（FR-GI-04）。
// ステンシルの印のある画素（トゥーン。Q-TOON-12）は飛ばす（0 を書く。トゥーンの描画経路が後で上書きする）。
// GBuffer の無い画素（深度 0）は、IBL のスタブと同じ放射輝度を書く。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2〜5 GBuffer0〜3 の SRV の番号
//             6 深度の SRV の番号  7 ステンシルの SRV の番号
//             8 クラスタの出力のバッファの SRV の番号  9 ClusterConstants のバイトオフセット
//             10 PunctualLightGpu の並びのバイトオフセット（どちらもリングの中）  11 影の定数のバイトオフセット
//             12 デバッグ表示（0 なし、1 ライティングのみ=Albedo を白にする、2 CSM の分割=分割の色を掛ける。FR-DBG-07）
//             13 SH9  14 プリフィルタ  15 DFG  16 プローブ  17 環境の強さ  18 反射の強さ
//             19 画面空間の AO の SRV（0xFFFFFFFF なら無し）  20 直接光に AO を掛ける割合
//             21 Contact Shadows のマスクの SRV（0xFFFFFFFF なら無し=1）  22 Contact Shadows の opacity
//             23 SCGI の放射照度（Upsample の出力）の SRV（0xFFFFFFFF なら無し=SH9 の拡散）
#include "Brdf.hlsli"
#include "ClusteredLighting.hlsli"
#include "EnvironmentIbl.hlsli"
#include "Exposure.hlsli"
#include "GBufferEncoding.hlsli"
#include "LightingStubs.hlsli"
#include "Shadows.hlsli"

cbuffer LightingConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint gbuffer0_index;
    uint gbuffer1_index;
    uint gbuffer2_index;
    uint gbuffer3_index;
    uint depth_index;
    uint stencil_index;
    uint cluster_buffer_index;
    uint cluster_constants_offset;
    uint punctual_lights_offset;
    uint shadow_ring_offset;
    uint lighting_debug;
    uint sh_index;
    uint prefilter_index;
    uint dfg_index;
    uint probe_index;
    float environment_intensity;
    float reflection_intensity;
    // 画面空間の AO（R32。0xFFFFFFFF なら無し=1）と、直接光に AO を掛ける割合。
    uint ao_index;
    float ao_direct_lighting_strength;
    // Contact Shadows のマスク（R32。1 が遮蔽なし）と強さ（FR-RND-09）。
    uint contact_shadows_index;
    float contact_shadows_opacity;
    // SCGI の放射照度（R16G16B16A16。0xFFFFFFFF なら無し）。
    uint scgi_irradiance_index;
};

static const uint LIGHTING_DEBUG_ONLY = 1;
static const uint LIGHTING_DEBUG_CASCADES = 2;
// 間接拡散の項だけを書く（FR-GI-04 の受け入れ条件 4。パストレーサの間接拡散と比べる）。
static const uint LIGHTING_DEBUG_INDIRECT_DIFFUSE = 3;
// 3 と同じで、空の画素も 0 にする（DeferredLightingMode::IndirectDiffuseOnly の測定。パストレーサの外れた光線は 0）。
static const uint LIGHTING_DEBUG_INDIRECT_DIFFUSE_MEASURE = 4;

// CSM の分割の色（カスケード 0〜3）。自前の設計で、隣のカスケードと見分けやすい 4 色にした。
static const float3 CASCADE_TINTS[4] = {float3(1.0, 0.35, 0.35), float3(0.35, 1.0, 0.35), float3(0.4, 0.5, 1.0),
                                         float3(1.0, 1.0, 0.35)};

static const uint FRAME_INVERSE_VIEW_PROJ = 128;
static const uint FRAME_CAMERA = 192;
static const uint FRAME_LIGHT_DIRECTION = 208;
static const uint FRAME_LIGHT_RADIANCE = 224;
static const uint FRAME_SCREEN = 240;
static const uint FRAME_EXPOSURE = 236;

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    // 画面全体を覆う 1 つの三角形。
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// Scene Color のアルファは、その画素に背景の色が残っている割合（Sky のパスが背景を塗る画素に 1 を書き、
// BackgroundExposure.hlsl が読む）。ここで描く画素に背景は無いので、どの出力も 0 を書く。
float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const int3 pixel = int3(int2(position.xy), 0);
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    const float depth = depth_texture.Load(pixel);
    if (depth <= 0.0)
    {
        // 間接拡散だけの表示では、空は面が無いので 0（パストレーサの正解も外れた光線は 0）。
        if (lighting_debug == LIGHTING_DEBUG_INDIRECT_DIFFUSE_MEASURE)
        {
            return float4(0, 0, 0, 0);
        }
        return float4(SampleIblSpecular(prefilter_index, float3(0, 1, 0), 0.0), 0.0);
    }
    Texture2D<uint2> stencil_texture = ResourceDescriptorHeap[stencil_index];
    if (stencil_texture.Load(pixel).y != 0)
    {
        return float4(0, 0, 0, 0);
    }

    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4x4 inverse_view_projection = float4x4(
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 16)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 32)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 48)));
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    const float3 to_light = asfloat(ring.Load3(frame_ring_offset + FRAME_LIGHT_DIRECTION));
    const float3 light_radiance = asfloat(ring.Load3(frame_ring_offset + FRAME_LIGHT_RADIANCE));
    const float4 screen = asfloat(ring.Load4(frame_ring_offset + FRAME_SCREEN));

    // 深度から世界座標を求める（Reverse-Z。D-CNV-02）。
    const float2 ndc = float2((position.x) * screen.z * 2.0 - 1.0, 1.0 - (position.y) * screen.w * 2.0);
    const float4 world_homogeneous = mul(float4(ndc, depth, 1.0), inverse_view_projection);
    const float3 world_position = world_homogeneous.xyz / world_homogeneous.w;

    Texture2D<float4> gbuffer0 = ResourceDescriptorHeap[gbuffer0_index];
    Texture2D<float4> gbuffer1 = ResourceDescriptorHeap[gbuffer1_index];
    Texture2D<float4> gbuffer2 = ResourceDescriptorHeap[gbuffer2_index];
    Texture2D<float4> gbuffer3 = ResourceDescriptorHeap[gbuffer3_index];
    const float4 g0 = gbuffer0.Load(pixel);
    const float4 g1 = gbuffer1.Load(pixel);
    const float4 g2 = gbuffer2.Load(pixel);
    const float3 emission = gbuffer3.Load(pixel).rgb;

    // ライティングのみ（URP の Lighting Debug Mode と同じ考え方）は、Albedo を白にして、同じライティングを通す。
    const float3 albedo = lighting_debug == LIGHTING_DEBUG_ONLY ? float3(1, 1, 1) : g0.rgb;
    const float metallic = g1.r;
    // 画面空間の AO は、マテリアルの AO に掛けて環境光へ、direct_lighting_strength の割合で直接光へ掛ける。
    float screen_space_ao = 1.0;
    if (ao_index != 0xFFFFFFFF)
    {
        Texture2D<float> ao_texture = ResourceDescriptorHeap[ao_index];
        screen_space_ao = ao_texture.Load(pixel);
    }
    const float occlusion = g1.a * screen_space_ao;
    const float direct_occlusion = lerp(1.0, screen_space_ao, ao_direct_lighting_strength);
    const float3 normal = DecodeNormalOct24(g2.rgb);
    const float smoothness = g2.a;

    const float perceptual_roughness = 1.0 - smoothness;
    const float roughness = max(perceptual_roughness * perceptual_roughness, MIN_ROUGHNESS);
    const float3 view = normalize(camera_position - world_position);
    const float n_dot_v = max(dot(normal, view), 1e-4);
    const float3 f0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
    const float3 diffuse_color = albedo * (1.0 - metallic);

    // 環境光（EnvironmentIbl.hlsli。大気から作った SH9、GGX プリフィルタ、DFG）。反射率は (f0 * A + B) にマルチスキャッタリングの補償を掛けたもの。拡散は、鏡面に回った分
    // を引いて、エネルギーを保つ。
    const float2 dfg = SampleDfg(dfg_index, perceptual_roughness, n_dot_v);
    const float3 specular_reflectance = (f0 * dfg.x + dfg.y) * MultiScatterCompensation(f0, dfg);
    const float3 reflection = reflect(-view, normal);
    float3 ambient_diffuse = SampleIblDiffuse(sh_index, normal) * environment_intensity;
    if (scgi_irradiance_index != 0xFFFFFFFF)
    {
        // SCGI の値は放射照度 E。拡散の放射輝度は E * albedo / π なので、SH9 の拡散（albedo を掛ける前の値）と同じ形に π で割る。
        Texture2D<float4> scgi_irradiance = ResourceDescriptorHeap[scgi_irradiance_index];
        ambient_diffuse = scgi_irradiance.Load(pixel).rgb / PI;
    }
    const float3 indirect_diffuse = diffuse_color * (1.0 - specular_reflectance) * ambient_diffuse * occlusion;
    if (lighting_debug == LIGHTING_DEBUG_INDIRECT_DIFFUSE || lighting_debug == LIGHTING_DEBUG_INDIRECT_DIFFUSE_MEASURE)
    {
        return float4(indirect_diffuse * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE)), 0.0);
    }
    float3 color = indirect_diffuse;
    color += specular_reflectance * SampleIblSpecularProbes(probe_index, prefilter_index, world_position, reflection, perceptual_roughness) * reflection_intensity *
             SpecularOcclusion(n_dot_v, occlusion, roughness);

    // Directional ライトの直接光。強さは、URP と同じく π を掛けた放射照度として扱う（拡散は albedo、鏡面は π * BRDF）。
    const float n_dot_l = saturate(dot(normal, to_light));
    if (n_dot_l > 0.0)
    {
        const float3 half_vector = normalize(view + to_light);
        const float n_dot_h = saturate(dot(normal, half_vector));
        const float v_dot_h = saturate(dot(view, half_vector));
        const float3 brdf = DiffuseTerm(diffuse_color, n_dot_v, n_dot_l, v_dot_h, perceptual_roughness) +
                            SpecularGgx(f0, roughness, n_dot_v, n_dot_l, n_dot_h, v_dot_h);
        float shadow = SampleDirectionalShadow(ring, shadow_ring_offset, world_position);
        if (contact_shadows_index != 0xFFFFFFFF)
        {
            Texture2D<float> contact_shadows = ResourceDescriptorHeap[contact_shadows_index];
            shadow = min(shadow, 1.0 - contact_shadows_opacity * (1.0 - contact_shadows.Load(pixel)));
        }
        color += brdf * PI * light_radiance * n_dot_l * shadow * direct_occlusion;
    }
    {
        const ClusterConstants cluster_constants = LoadClusterConstants(ring, cluster_constants_offset);
        ByteAddressBuffer clusters = ResourceDescriptorHeap[cluster_buffer_index];
        const float view_depth = mul(float4(world_position, 1.0), cluster_constants.view).z;
        const uint cluster_index = ComputeClusterIndex(cluster_constants, uint2(position.xy), view_depth);
        color += AccumulatePunctualLights(ring, punctual_lights_offset, shadow_ring_offset, clusters,
                                          cluster_index, world_position,
                                          normal, view, diffuse_color, f0, roughness, n_dot_v) *
                 direct_occlusion;
    }
    color += GiStub(world_position, normal);
    // ライティングのみは、拡散と鏡面の直接光と環境光だけを見せる（自発光は入れない）。
    if (lighting_debug != LIGHTING_DEBUG_ONLY)
    {
        color += emission;
    }
    if (lighting_debug == LIGHTING_DEBUG_CASCADES)
    {
        const uint cascade = SelectCascade(ring, shadow_ring_offset, world_position);
        color *= cascade == NO_SHADOW_INDEX ? float3(1, 1, 1) : CASCADE_TINTS[cascade];
    }
    return float4(color * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE)), 0.0);
}

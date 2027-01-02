// 半透明の Lit の光の計算。メッシュの半透明（Transparent.hlsl）と、粒（ParticlesLit.hlsl）が使う。
// 空気遠近、プリエクスポージャ、アルファは、重ね方で掛け方が違うので、呼ぶ側で掛ける。
#ifndef TRANSPARENT_LIGHTING_HLSLI
#define TRANSPARENT_LIGHTING_HLSLI

#include "Brdf.hlsli"
#include "ClusteredLighting.hlsli"
#include "DrawCommon.hlsli"
#include "EnvironmentIbl.hlsli"
#include "LightingStubs.hlsli"
#include "Shadows.hlsli"

struct TransparentSurface
{
    float3 world_position;
    float3 normal;  // 世界。長さ 1
    float3 albedo;
    float metallic;
    float smoothness;
    float occlusion;
    float3 emission;
};

// position は SV_Position。
float3 ShadeTransparentLit(ByteAddressBuffer ring, TransparentSurface surface, float4 position)
{
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    const float3 to_light = asfloat(ring.Load3(frame_ring_offset + FRAME_LIGHT_DIRECTION));
    const float3 light_radiance = asfloat(ring.Load3(frame_ring_offset + FRAME_LIGHT_RADIANCE));
    const float perceptual_roughness = 1.0 - saturate(surface.smoothness);
    const float roughness = max(perceptual_roughness * perceptual_roughness, MIN_ROUGHNESS);
    const float3 view = normalize(camera_position - surface.world_position);
    const float n_dot_v = max(dot(surface.normal, view), 1e-4);
    const float3 f0 = lerp(float3(0.04, 0.04, 0.04), surface.albedo, saturate(surface.metallic));
    const float3 diffuse_color = surface.albedo * (1.0 - saturate(surface.metallic));

    // 環境光は Deferred Lighting と同じ式（IBL のスタブ）。
    const float2 dfg = SampleDfg(dfg_index, perceptual_roughness, n_dot_v);
    const float3 specular_reflectance = (f0 * dfg.x + dfg.y) * MultiScatterCompensation(f0, dfg);
    const float3 reflection = reflect(-view, surface.normal);
    float3 color = diffuse_color * (1.0 - specular_reflectance) * SampleIblDiffuse(sh_index, surface.normal) * surface.occlusion;
    color += specular_reflectance * SampleIblSpecularProbes(probe_index, prefilter_index, surface.world_position, reflection, perceptual_roughness) *
             SpecularOcclusion(n_dot_v, surface.occlusion, roughness);

    const float n_dot_l = saturate(dot(surface.normal, to_light));
    if (n_dot_l > 0.0)
    {
        const float3 half_vector = normalize(view + to_light);
        const float n_dot_h = saturate(dot(surface.normal, half_vector));
        const float v_dot_h = saturate(dot(view, half_vector));
        const float3 brdf = DiffuseTerm(diffuse_color, n_dot_v, n_dot_l, v_dot_h, perceptual_roughness) +
                            SpecularGgx(f0, roughness, n_dot_v, n_dot_l, n_dot_h, v_dot_h);
        color += brdf * PI * light_radiance * n_dot_l *
                 SampleDirectionalShadow(ring, shadow_ring_offset, surface.world_position);
    }

    const ClusterConstants cluster_constants = LoadClusterConstants(ring, cluster_constants_offset);
    ByteAddressBuffer clusters = ResourceDescriptorHeap[cluster_buffer_index];
    const float view_depth = mul(float4(surface.world_position, 1.0), cluster_constants.view).z;
    const uint cluster_index = ComputeClusterIndex(cluster_constants, uint2(position.xy), view_depth);
    color += AccumulatePunctualLights(ring, punctual_lights_offset, shadow_ring_offset, clusters,
                                      cluster_index, surface.world_position,
                                      surface.normal, view, diffuse_color, f0, roughness, n_dot_v);
    color += surface.emission;
    return color;
}

#endif

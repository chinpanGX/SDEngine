// クラスタのライトリストを読んで Point と Spot の直接光を足す（FR-RND-03）。Deferred Lighting と Transparent が共有する
// （トゥーン FR-TOON-03 も使う）。式は RenderPipeline/PunctualLights.h と同じ。
// 強さは、Directional と同じ扱い（BRDF に π を掛ける。強さの値を、Unity の Light と同じ明るさにするため）。
// 光度（cd）の Point が、距離 1 m で、同じ数の lux の Directional と同じ明るさになる。
#ifndef CLUSTERED_LIGHTING_HLSLI
#define CLUSTERED_LIGHTING_HLSLI

#include "Brdf.hlsli"
#include "ClusterGrid.hlsli"
#include "Shadows.hlsli"

// 距離による減衰。逆 2 乗に、range で 0 へ落とす窓関数 saturate(1 - (d / range)^4)^2 を掛ける
// （窓関数は、Karis の Real Shading in Unreal Engine 4（2013）の式）。
float DistanceAttenuation(float distance, float range)
{
    const float squared = max(distance * distance, 1e-4);
    const float ratio = distance / max(range, 1e-4);
    const float ratio2 = ratio * ratio;
    const float window = saturate(1.0 - ratio2 * ratio2);
    return window * window / squared;
}

// Spot の円錐の縁の減衰。内側と外側の角度の cos のあいだを 0〜1 にして、2 乗する
// （Lagarde と de Rousiers の Moving Frostbite to PBR（2014）の式。glTF の KHR_lights_punctual の仕様も同じ式）。
float SpotAttenuation(float cos_angle, float spot_angle_scale, float spot_angle_offset)
{
    const float fade = saturate(cos_angle * spot_angle_scale + spot_angle_offset);
    return fade * fade;
}

// 1 つのクラスタが指すライトの直接光。lights_offset は、リングの中の PunctualLightGpu の並びの場所。shadow_offset は
// ShadowConstants の場所（影の項は Shadows.hlsli。FR-RND-04）。
float3 AccumulatePunctualLights(ByteAddressBuffer ring, uint lights_offset, uint shadow_offset,
                                ByteAddressBuffer clusters,
                                uint cluster_index, float3 world_position, float3 normal, float3 view,
                                float3 diffuse_color, float3 f0, float roughness, float n_dot_v)
{
    const uint count = min(clusters.Load(CLUSTER_COUNTS_OFFSET + cluster_index * 4), MAX_LIGHTS_PER_CLUSTER);
    const uint index_base = CLUSTER_INDICES_OFFSET + cluster_index * MAX_LIGHTS_PER_CLUSTER * 4;
    float3 result = float3(0.0, 0.0, 0.0);
    for (uint i = 0; i < count; ++i)
    {
        const uint base = lights_offset + clusters.Load(index_base + i * 4) * 64;
        const float4 position_range = asfloat(ring.Load4(base));
        const float3 to_light = position_range.xyz - world_position;
        const float distance = length(to_light);
        if (distance >= position_range.w)
        {
            continue;
        }
        const float3 light_direction = to_light / max(distance, 1e-4);
        const float n_dot_l = saturate(dot(normal, light_direction));
        if (n_dot_l <= 0.0)
        {
            continue;
        }
        const float3 radiance = asfloat(ring.Load3(base + 16));
        float attenuation = DistanceAttenuation(distance, position_range.w);
        const bool is_spot = ring.Load(base + 52) == 1;
        if (is_spot)
        {
            const float spot_angle_scale = asfloat(ring.Load(base + 28));
            const float3 spot_direction = asfloat(ring.Load3(base + 32));
            const float spot_angle_offset = asfloat(ring.Load(base + 44));
            attenuation *= SpotAttenuation(dot(-light_direction, spot_direction), spot_angle_scale, spot_angle_offset);
        }
        const float3 half_vector = normalize(view + light_direction);
        const float n_dot_h = saturate(dot(normal, half_vector));
        const float v_dot_h = saturate(dot(view, half_vector));
        const float3 brdf =
            DiffuseTerm(diffuse_color, n_dot_v, n_dot_l, v_dot_h, sqrt(roughness)) + SpecularGgx(f0, roughness, n_dot_v, n_dot_l, n_dot_h, v_dot_h);
        const float shadow = SamplePunctualShadow(ring, shadow_offset, ring.Load(base + 56), is_spot,
                                                  position_range.xyz, world_position);
        result += brdf * PI * radiance * attenuation * n_dot_l * shadow;
    }
    return result;
}

#endif

// SCGI の Trace。選んだパッチから余弦の分布でレイを飛ばし、当たった面の直接光と
// その面のパッチの放射照度（前のフレームまでの値。多重バウンスになる）を集めて、時間方向にならす。
#include "../Raytracing/RaytracingCommon.hlsli"
#include "../PathTracer/PathTracerRandom.h"
#include "SurfaceCacheCommon.hlsli"
#include "SurfaceCacheRaytracing.hlsli"
#include "../Sh9.hlsli"

// shortcut: 空は SH9 の放射照度を π で割った値（向きごとの細かい明るさは無い）、
// 空の映り込みが要るようになったら空のキューブを読む
float3 SkyRadiance(float3 direction)
{
    StructuredBuffer<float4> sky = ResourceDescriptorHeap[sky_sh_index];
    float3 coefficients[9];
    for (uint index = 0; index < 9; ++index)
    {
        coefficients[index] = sky[index].rgb;
    }
    return max(EvaluateSh9Irradiance(coefficients, direction), 0.0f) / PI;
}

// 拡散だけの直接光（PathTracer.hlsl の EstimateDirect と同じ光源の扱い）。
float3 EstimateDirectDiffuse(RaytracingAccelerationStructure scene, SurfaceHit hit, float3 albedo)
{
    StructuredBuffer<LightRow> lights = ResourceDescriptorHeap[light_table_index];
    const float3 origin = hit.position + hit.geometric_normal * RAY_OFFSET;
    float3 result = 0.0f;
    for (uint index = 0; index < light_count; ++index)
    {
        const LightRow light = lights[index];
        float3 to_light = light.direction;
        float distance = RAY_T_MAX;
        float3 radiance = light.radiance;
        if (light.type != LIGHT_DIRECTIONAL)
        {
            const float3 delta = light.position - hit.position;
            distance = length(delta);
            if (distance <= 2.0f * RAY_OFFSET)
            {
                continue;
            }
            to_light = delta / distance;
            float attenuation = DistanceAttenuation(distance, light.range);
            const float fade = saturate(dot(-to_light, light.direction) * light.spot_scale + light.spot_offset);
            attenuation *= fade * fade;
            radiance *= attenuation;
            distance -= 2.0f * RAY_OFFSET;
        }
        const float n_dot_l = dot(hit.normal, to_light);
        if (n_dot_l <= 0.0f || dot(hit.geometric_normal, to_light) <= 0.0f || MaxComponent(radiance) <= 0.0f)
        {
            continue;
        }
        if (IsOccluded(scene, origin, to_light, distance))
        {
            continue;
        }
        result += albedo / PI * radiance * n_dot_l;
    }
    return result;
}

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    RWStructuredBuffer<uint> counters = ResourceDescriptorHeap[counter_uav];
    if (id.x >= min(counters[COUNTER_UPDATE], patch_budget))
    {
        return;
    }
    RWStructuredBuffer<uint> update_list = ResourceDescriptorHeap[update_list_uav];
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    RWStructuredBuffer<PatchGeometry> geometry = ResourceDescriptorHeap[geometry_uav];
    const uint slot = update_list[id.x];
    const PatchEntry entry = patches[slot];
    if (!IsLivePatchKey(entry.key))
    {
        return;
    }
    if (mode == MODE_SECOND)
    {
        const float apply_weight = max(1.0f / float(entry.sample_count + 1), 1.0f - saturate(temporal_smoothing));
        patches[slot].irradiance = lerp(entry.irradiance, entry.pending_irradiance, apply_weight);
        patches[slot].sample_count = min(entry.sample_count + 1, 0xffffu);
        patches[slot].last_traced_frame = frame_index;
        return;
    }
    const PatchGeometry patch_point = geometry[slot];
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[tlas_index];
    StructuredBuffer<MaterialRow> materials = ResourceDescriptorHeap[material_table_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];

    float3 tangent;
    float3 bitangent;
    MakeBasis(patch_point.normal, tangent, bitangent);
    const float3 origin = patch_point.position + patch_point.normal * RAY_OFFSET;
    const float half_extent = clipmap_size * 0.5f;
    // 蓄積の少ないパッチは Warm Up のレイの数（ray_count の上位 16 bit）で Trace する（FR-GI-05）。
    const uint normal_rays = ray_count & kRayCountMask;
    const uint warm_up_rays = ray_count >> kRayCountShift;
    const uint rays = max(entry.sample_count < kWarmUpSampleThreshold ? warm_up_rays : normal_rays, 1u);
    float3 sum = 0.0f;
    for (uint ray_index = 0; ray_index < rays; ++ray_index)
    {
        uint random = PcgHash(MakeSampleSeed(slot, frame_index, ray_index, seed));
        const float u1 = NextRandomFloat(random);
        const float u2 = NextRandomFloat(random);
        const float3 local = SampleCosine(u1, u2);
        const float3 direction = normalize(tangent * local.x + bitangent * local.y + patch_point.normal * local.z);
        const SurfaceHit hit = TraceClosest(scene, origin, direction);
        const float3 from_camera = abs(hit.position - camera_position);
        const bool outside = max(from_camera.x, max(from_camera.y, from_camera.z)) > half_extent;
        // distance_fallback が有効なら、クリップマップの外に当たったレイは空として扱う。
        if (!hit.valid || (distance_fallback != 0 && outside))
        {
            sum += SkyRadiance(direction);
            continue;
        }
        const MaterialRow material = materials[hit.row];
        Texture2D<float4> base_texture = ResourceDescriptorHeap[NonUniformResourceIndex(material.base_texture)];
        Texture2D<float4> emission_texture = ResourceDescriptorHeap[NonUniformResourceIndex(material.emission_texture)];
        const float3 albedo = material.base_color.rgb * base_texture.SampleLevel(linear_sampler, hit.uv, 0.0f).rgb *
                              (1.0f - material.metallic);
        float3 radiance = material.emission * emission_texture.SampleLevel(linear_sampler, hit.uv, 0.0f).rgb;
        radiance += EstimateDirectDiffuse(scene, hit, albedo);
        const uint64_t hit_key = MakePatchKeyAt(hit.position, hit.geometric_normal);
        if (hit_key != kEmptyPatchKey)
        {
            const uint hit_slot = FindPatchSlot(patches, hit_key);
            if (hit_slot != INVALID_PATCH_SLOT && patches[hit_slot].sample_count > 0)
            {
                radiance += albedo / PI * patches[hit_slot].irradiance;
            }
        }
        sum += radiance;
    }
    // 余弦の分布なので、放射照度は π x 平均。
    const float3 estimate = PI * sum / float(rays);
    patches[slot].pending_irradiance = estimate;
}

// SCGI の Trace の共有部分。RayQuery の版（Trace.hlsl）と SER の版（TraceSer.hlsl）が同じ関数で
// 当たった先を陰影付けして書き込むので、2 つの版の差は並べ替えだけになる。
#ifndef SDENGINE_SURFACE_CACHE_TRACE_COMMON_HLSLI
#define SDENGINE_SURFACE_CACHE_TRACE_COMMON_HLSLI
#include "../Raytracing/RaytracingCommon.hlsli"
#include "../PathTracer/PathTracerRandom.h"
#include "SurfaceCacheCommon.hlsli"
#include "SurfaceCacheRaytracing.hlsli"
#include "../Sh9.hlsli"

// 空は SH9 の放射照度を π で割った値で、向きごとの細かい明るさは無い。空の映り込みが要るようになったら、
// 空のキューブを読む。sky_sh_index の表は 1 行で、x が SH9 のバッファの UAV の番号（ビット列）、y が強さ。
// SH9 は Environment のパスが UAV で書くバッファなので、同じ UAV の記述子で読む。
float3 SkyRadiance(float3 direction)
{
    StructuredBuffer<float4> sky = ResourceDescriptorHeap[sky_sh_index];
    const uint sh_uav_index = asuint(sky[0].x);
    if (sh_uav_index == 0xFFFFFFFFu)
    {
        return 0.0f;
    }
    RWStructuredBuffer<float4> sh = ResourceDescriptorHeap[sh_uav_index];
    float3 coefficients[9];
    for (uint index = 0; index < 9; ++index)
    {
        coefficients[index] = sh[index].rgb * sky[0].y;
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

// update_list の index 番目のパッチを Trace するか。するなら slot にパッチの表の番号を返す。
bool LoadTracedPatch(uint index, RWStructuredBuffer<PatchEntry> patches, out uint slot)
{
    slot = INVALID_PATCH_SLOT;
    RWStructuredBuffer<uint> counters = ResourceDescriptorHeap[counter_uav];
    if (index >= min(counters[COUNTER_UPDATE], patch_budget))
    {
        return false;
    }
    RWStructuredBuffer<uint> update_list = ResourceDescriptorHeap[update_list_uav];
    slot = update_list[index];
    return IsLivePatchKey(patches[slot].key);
}

// 蓄積の少ないパッチは Warm Up のレイの数（ray_count の上位 16 bit）で Trace する。
uint PatchRayCount(PatchEntry entry)
{
    const uint normal_rays = ray_count & RAY_COUNT_MASK;
    const uint warm_up_rays = ray_count >> RAY_COUNT_SHIFT;
    return max(entry.sample_count < WARM_UP_SAMPLE_THRESHOLD ? warm_up_rays : normal_rays, 1u);
}

// パッチから飛ばす ray_index 本目のレイの向き（余弦の分布）。
float3 PatchRayDirection(PatchGeometry patch_point, float3 tangent, float3 bitangent, uint slot, uint ray_index)
{
    uint random = PcgHash(MakeSampleSeed(slot, frame_index, ray_index, seed));
    const float u1 = NextRandomFloat(random);
    const float u2 = NextRandomFloat(random);
    const float3 local = SampleCosine(u1, u2);
    return normalize(tangent * local.x + bitangent * local.y + patch_point.normal * local.z);
}

// レイの当たった先から来る放射輝度（当たった面の放射と直接光と、その面のパッチの放射照度）。
float3 ShadePatchHit(RaytracingAccelerationStructure scene, RWStructuredBuffer<PatchEntry> patches, SurfaceHit hit,
                     float3 direction)
{
    const float3 from_camera = abs(hit.position - camera_position);
    const bool outside = max(from_camera.x, max(from_camera.y, from_camera.z)) > clipmap_size * 0.5f;
    // distance_fallback が有効なら、クリップマップの外に当たったレイは空として扱う。
    if (!hit.valid || (distance_fallback != 0 && outside))
    {
        return SkyRadiance(direction);
    }
    StructuredBuffer<MaterialRow> materials = ResourceDescriptorHeap[material_table_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    const MaterialRow material = materials[hit.row];
    Texture2D<float4> base_texture = ResourceDescriptorHeap[NonUniformResourceIndex(material.base_texture)];
    Texture2D<float4> emission_texture = ResourceDescriptorHeap[NonUniformResourceIndex(material.emission_texture)];
    const float3 albedo =
        material.base_color.rgb * base_texture.SampleLevel(linear_sampler, hit.uv, 0.0f).rgb * (1.0f - material.metallic);
    float3 radiance = material.emission * emission_texture.SampleLevel(linear_sampler, hit.uv, 0.0f).rgb;
    radiance += EstimateDirectDiffuse(scene, hit, albedo);
    const uint64_t hit_key = MakePatchKeyAt(hit.position, hit.geometric_normal);
    if (hit_key != EMPTY_PATCH_KEY)
    {
        const uint hit_slot = FindPatchSlot(patches, hit_key);
        if (hit_slot != INVALID_PATCH_SLOT && patches[hit_slot].sample_count > 0)
        {
            radiance += albedo / PI * patches[hit_slot].irradiance;
        }
    }
    return radiance;
}

// 余弦の分布なので、放射照度は π x 平均。反映は MODE_SECOND の別のディスパッチで行う（結果が実行の順に依らないように）。
void WritePatchRadiance(RWStructuredBuffer<PatchEntry> patches, uint slot, float3 sum, uint rays)
{
    patches[slot].pending_irradiance = PI * sum / float(rays);
}
#endif

// SCGI の Trace。選んだパッチから余弦の分布でレイを飛ばし、当たった面の直接光と
// その面のパッチの放射照度（前のフレームまでの値。多重バウンスになる）を集めて、時間方向にならす。
// 陰影付けと書き込みは TraceCommon.hlsli（SER の版の TraceSer.hlsl と共有）。
#include "TraceCommon.hlsli"

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    uint slot;
    if (!LoadTracedPatch(id.x, patches, slot))
    {
        return;
    }
    const PatchEntry entry = patches[slot];
    if (mode == MODE_SECOND)
    {
        const float apply_weight = max(1.0f / float(entry.sample_count + 1), 1.0f - saturate(temporal_smoothing));
        patches[slot].irradiance = lerp(entry.irradiance, entry.pending_irradiance, apply_weight);
        patches[slot].sample_count = min(entry.sample_count + 1, 0xffffu);
        patches[slot].last_traced_frame = frame_index;
        return;
    }
    RWStructuredBuffer<PatchGeometry> geometry = ResourceDescriptorHeap[geometry_uav];
    const PatchGeometry patch_point = geometry[slot];
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[tlas_index];

    float3 tangent;
    float3 bitangent;
    MakeBasis(patch_point.normal, tangent, bitangent);
    const float3 origin = patch_point.position + patch_point.normal * RAY_OFFSET;
    const uint rays = PatchRayCount(entry);
    float3 sum = 0.0f;
    for (uint ray_index = 0; ray_index < rays; ++ray_index)
    {
        const float3 direction = PatchRayDirection(patch_point, tangent, bitangent, slot, ray_index);
        sum += ShadePatchHit(scene, patches, TraceClosest(scene, origin, direction), direction);
    }
    WritePatchRadiance(patches, slot, sum, rays);
}

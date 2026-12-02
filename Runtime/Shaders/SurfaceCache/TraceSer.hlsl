// SCGI の Trace の SER（Shader Execution Reordering、SM 6.9）の版。SM 6.9 の並べ替えはレイ生成シェーダでしか
// 使えないので、DispatchRays で起こす。トレース、並べ替え、陰影付けの順で、陰影付けと書き込みは
// RayQuery の版（Trace.hlsl）と同じ TraceCommon.hlsli の関数を使う。MODE_SECOND（反映）は Trace.hlsl のまま。
#include "TraceCommon.hlsli"

// HitObject::TraceRay に要る payload。当たった先は HitObject から読むので、中身は使わない。
struct [raypayload] TracePayload
{
    uint unused : write(caller) : read(miss);
};

// 並べ替えのキー。当たった先の表の行（マテリアルの番号）にし、外れたレイは 0。
uint MakeReorderKey(dx::HitObject hit)
{
    return hit.IsHit() ? hit.GetInstanceID() : 0u;
}

// キーの下から何 bit を並べ替えに使うか。
static const uint REORDER_KEY_BITS = 2u;

[shader("raygeneration")]
void RayGenMain()
{
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    uint slot;
    if (!LoadTracedPatch(DispatchRaysIndex().x, patches, slot))
    {
        return;
    }
    const PatchEntry entry = patches[slot];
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
        RayDesc ray;
        ray.Origin = origin;
        ray.TMin = 0.0f;
        ray.Direction = direction;
        ray.TMax = RAY_T_MAX;
        TracePayload payload;
        payload.unused = 0;
        const dx::HitObject hit = dx::HitObject::TraceRay(scene, RAY_FLAG_FORCE_OPAQUE, 0xFF, 0, 1, 0, ray, payload);
        dx::MaybeReorderThread(hit, MakeReorderKey(hit), REORDER_KEY_BITS);
        SurfaceHit surface = MakeMissedHit();
        if (hit.IsHit())
        {
            BuiltInTriangleIntersectionAttributes attributes;
            hit.GetAttributes(attributes);
            surface = MakeSurfaceHit(hit.GetInstanceID(), hit.GetPrimitiveIndex(), attributes.barycentrics, direction);
        }
        sum += ShadePatchHit(scene, patches, surface, direction);
    }
    WritePatchRadiance(patches, slot, sum, rays);
}

[shader("miss")]
void MissMain(inout TracePayload payload)
{
}

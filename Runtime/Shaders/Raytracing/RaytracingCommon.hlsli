// DXR 1.1 のインライン RayQuery の共通部（FR-GI-01）。FR-GI-02 と FR-GI-03 も使う。
#ifndef RAYTRACING_COMMON_HLSLI
#define RAYTRACING_COMMON_HLSLI

#include "RaytracingInstance.h"

// 影のレイ。TMin 0、TMax 1000 m。何かに当たれば遮られている（1 つ目の当たりで止める）。
static const float SHADOW_RAY_T_MAX = 1000.0f;

bool TraceShadowRay(RaytracingAccelerationStructure scene, float3 origin, float3 direction)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.TMin = 0.0f;
    ray.Direction = direction;
    ray.TMax = SHADOW_RAY_T_MAX;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE> query;
    query.TraceRayInline(scene, 0, 0xFF, ray);
    query.Proceed();
    return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

RaytracingInstanceData LoadInstance(StructuredBuffer<RaytracingInstanceData> table, uint instance_id)
{
    return table[instance_id];
}

// インスタンスの三角形の位置（オブジェクト空間）。頂点の先頭 12 バイトが位置。
void LoadTriangle(RaytracingInstanceData instance, uint primitive_index, out float3 p0, out float3 p1, out float3 p2)
{
    ByteAddressBuffer indices = ResourceDescriptorHeap[instance.index_index];
    ByteAddressBuffer vertices = ResourceDescriptorHeap[instance.vertex_index];
    const uint3 index = indices.Load3(primitive_index * 12);
    p0 = asfloat(vertices.Load3(index.x * instance.vertex_stride));
    p1 = asfloat(vertices.Load3(index.y * instance.vertex_stride));
    p2 = asfloat(vertices.Load3(index.z * instance.vertex_stride));
}

#endif

// RayQuery の動作確認用（FR-GI-01 のテストが使う）。レイ 1 本を 1 スレッドが受け持ち、当たったかを出力へ書く。
//
// ルート定数: 0 レイの並び（StructuredBuffer<ProbeRay>）の SRV の番号  1 出力（RWStructuredBuffer<uint>）の UAV の番号
//             2 レイの数  3 TLAS の SRV の番号

cbuffer ProbeConstants : register(b0)
{
    uint ray_index;
    uint output_index;
    uint ray_count;
    uint tlas_index;
};

struct ProbeRay
{
    float3 origin;
    float t_min;
    float3 direction;
    float t_max;
};

[numthreads(64, 1, 1)] void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= ray_count)
    {
        return;
    }
    StructuredBuffer<ProbeRay> rays = ResourceDescriptorHeap[ray_index];
    RWStructuredBuffer<uint> output = ResourceDescriptorHeap[output_index];
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[tlas_index];

    const ProbeRay probe = rays[id.x];
    RayDesc ray;
    ray.Origin = probe.origin;
    ray.TMin = probe.t_min;
    ray.Direction = probe.direction;
    ray.TMax = probe.t_max;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE> query;
    query.TraceRayInline(scene, 0, 0xFF, ray);
    query.Proceed();
    output[id.x] = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 1u : 0u;
}

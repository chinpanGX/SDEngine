// パス 7: Clustered Light Culling（FR-RND-03、D-RND-05）。クラスタ 1 つを 1 スレッドが受け持ち、Point と Spot を囲む球と
// クラスタの AABB（ビュー空間）が重なるライトの番号を、ライトの番号の順に並べる。1 クラスタの上限を超えた分は捨てて、
// 捨てた数をカウンタ（出力のバッファの先頭）に足す。
//
// ルート定数: 0 アップロードのリング全体の SRV の番号  1 ClusterConstants のバイトオフセット
//             2 PunctualLightGpu の並びのバイトオフセット  3 出力のバッファの UAV の番号
#include "ClusterGrid.hlsli"

cbuffer CullConstants : register(b0)
{
    uint ring_index;
    uint constants_offset;
    uint lights_offset;
    uint output_index;
};

static const uint LIGHT_STRIDE = 64;
static const uint LIGHT_TYPE_SPOT = 1;

// カウンタを 0 にする（毎フレームの最初。1 スレッドだけ）。
[numthreads(1, 1, 1)] void ClearMain()
{
    RWByteAddressBuffer output = ResourceDescriptorHeap[output_index];
    output.Store(CLUSTER_DROPPED_OFFSET, 0);
}

[numthreads(64, 1, 1)] void CSMain(uint3 id : SV_DispatchThreadID)
{
    const uint cluster = id.x;
    if (cluster >= CLUSTER_COUNT)
    {
        return;
    }
    ByteAddressBuffer ring = ResourceDescriptorHeap[ring_index];
    RWByteAddressBuffer output = ResourceDescriptorHeap[output_index];
    const ClusterConstants constants = LoadClusterConstants(ring, constants_offset);
    float3 bounds_min;
    float3 bounds_max;
    ComputeClusterBounds(constants, cluster, bounds_min, bounds_max);

    uint count = 0;
    uint dropped = 0;
    const uint index_base = CLUSTER_INDICES_OFFSET + cluster * MAX_LIGHTS_PER_CLUSTER * 4;
    for (uint light_index = 0; light_index < constants.light_count; ++light_index)
    {
        const uint base = lights_offset + light_index * LIGHT_STRIDE;
        const float4 position_range = asfloat(ring.Load4(base));
        float3 center_world = position_range.xyz;
        float radius = position_range.w;
        const uint type = ring.Load(base + 52);
        if (type == LIGHT_TYPE_SPOT)
        {
            const float3 direction = asfloat(ring.Load3(base + 32));
            const float cos_outer = asfloat(ring.Load(base + 48));
            const float cos_squared = cos_outer * cos_outer;
            float distance = 0.0;
            if (cos_outer > 0.0 && cos_squared > 0.5)
            {
                distance = position_range.w / (2.0 * cos_squared);
                radius = distance;
            }
            else if (cos_outer > 0.0)
            {
                distance = position_range.w;
                radius = position_range.w * sqrt(max(1.0 - cos_squared, 0.0)) / cos_outer;
            }
            center_world = position_range.xyz + direction * distance;
        }
        const float3 center = mul(float4(center_world, 1.0), constants.view).xyz;
        const float3 delta = max(max(bounds_min - center, center - bounds_max), 0.0);
        if (dot(delta, delta) <= radius * radius)
        {
            if (count < MAX_LIGHTS_PER_CLUSTER)
            {
                output.Store(index_base + count * 4, light_index);
                ++count;
            }
            else
            {
                ++dropped;
            }
        }
    }
    output.Store(CLUSTER_COUNTS_OFFSET + cluster * 4, count);
    if (dropped > 0)
    {
        uint previous;
        output.InterlockedAdd(CLUSTER_DROPPED_OFFSET, dropped, previous);
    }
}

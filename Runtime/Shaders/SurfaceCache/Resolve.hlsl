// SCGI の Resolve（FR-GI-04）。半解像度の画素ごとに、面の位置と法線からパッチの放射照度を引く。
// MakePatchKeyAt と同じく法線の向きへ 1/4 セルずらした位置で、同じ法線の方向（SelectNormalOctant）の 8 つの隣のセルを
// trilinear に混ぜる。無いパッチ（まだ測っていないものも）は重みから外し、全部無ければ空の SH9 を使う。
// 出力: rgb が放射照度、a が 1（面がある）か 0（空）。
#include "SurfaceCacheResolveCommon.hlsli"

float3 ResolveIrradiance(float3 position, float3 normal)
{
    const float3 offset = abs(position - camera_position);
    const uint level = SelectClipmapLevel(max(offset.x, max(offset.y, offset.z)), clipmap_size);
    if (level >= kClipmapLevelCount)
    {
        return SkyIrradiance(normal);
    }
    const float cell_size = GetPatchCellSize(level, clipmap_size);
    const float3 shifted = position + normal * (cell_size * 0.25f);
    // セルの中心を格子点とみなす。
    const float3 grid = shifted / cell_size - 0.5f;
    const float3 base = floor(grid);
    const float3 fraction = grid - base;
    const uint octant = SelectNormalOctant(normal.x, normal.y, normal.z);
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    float3 sum = 0.0f;
    float weight_sum = 0.0f;
    for (uint corner = 0; corner < 8; ++corner)
    {
        const int3 corner_offset = int3(corner & 1, (corner >> 1) & 1, (corner >> 2) & 1);
        const int3 cell = int3(base) + corner_offset;
        const uint slot = FindResolvePatchSlot(patches, MakePatchKey(level, cell, octant));
        if (slot == INVALID_PATCH_SLOT || patches[slot].sample_count == 0)
        {
            continue;
        }
        const float3 axis_weight = lerp(1.0f - fraction, fraction, float3(corner_offset));
        const float weight = axis_weight.x * axis_weight.y * axis_weight.z;
        sum += patches[slot].irradiance * weight;
        weight_sum += weight;
    }
    return weight_sum > 1e-4f ? sum / weight_sum : SkyIrradiance(normal);
}

[numthreads(8, 8, 1)] void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= output_width || id.y >= output_height)
    {
        return;
    }
    RWTexture2D<float4> output = ResourceDescriptorHeap[output_uav];
    float3 position;
    float3 normal;
    if (!LoadSurface(ToGuidePixel(int2(id.xy), uint2(output_width, output_height)), position, normal))
    {
        output[id.xy] = 0.0f;
        return;
    }
    output[id.xy] = float4(ResolveIrradiance(position, normal), 1.0f);
}

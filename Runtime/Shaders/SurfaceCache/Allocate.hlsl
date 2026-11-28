// SCGI の Allocate（FR-GI-03）。画面のサンプルの位置と法線からキーを作り、無ければパッチを表に足す。
#include "SurfaceCacheCommon.hlsli"

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    RWStructuredBuffer<PatchGeometry> geometry = ResourceDescriptorHeap[geometry_uav];
    if (mode == MODE_RESET)
    {
        if (id.x < kPatchTableCapacity)
        {
            patches[id.x] = (PatchEntry)0;
            geometry[id.x] = (PatchGeometry)0;
        }
        if (id.x < COUNTER_COUNT)
        {
            RWStructuredBuffer<uint> counters = ResourceDescriptorHeap[counter_uav];
            counters[id.x] = 0;
        }
        return;
    }
    if (id.x >= sample_total)
    {
        return;
    }
    StructuredBuffer<SurfaceCacheSample> samples = ResourceDescriptorHeap[sample_buffer_srv];
    const SurfaceCacheSample surface = samples[id.x];
    if (surface.valid == 0)
    {
        return;
    }
    const uint64_t key = MakePatchKeyAt(surface.position, surface.normal);
    if (key == kEmptyPatchKey)
    {
        return;
    }
    bool created;
    const uint slot = FindOrAllocatePatchSlot(patches, key, created);
    if (slot == INVALID_PATCH_SLOT)
    {
        return;
    }
    if (created)
    {
        patches[slot].key = key;
        patches[slot].irradiance = 0.0f;
        patches[slot].sample_count = 0;
        patches[slot].last_traced_frame = 0;
        patches[slot].allocated_frame = frame_index;
    }
    patches[slot].last_seen_frame = frame_index;
    // 同じパッチのサンプルは、最後に書いたものが残る。
    PatchGeometry point_on_patch;
    point_on_patch.position = surface.position;
    point_on_patch.padding0 = 0.0f;
    point_on_patch.normal = surface.normal;
    point_on_patch.padding1 = 0.0f;
    geometry[slot] = point_on_patch;
}

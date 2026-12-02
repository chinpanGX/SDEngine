// SCGI の Allocate。画面のサンプルの位置と法線からキーを作り、無ければパッチを表に足す。
#include "SurfaceCacheCommon.hlsli"

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    RWStructuredBuffer<PatchGeometry> geometry = ResourceDescriptorHeap[geometry_uav];
    if (mode == MODE_RESET)
    {
        if (id.x < GetPatchCapacity(patches))
        {
            patches[id.x] = (PatchEntry)0;
            geometry[id.x] = (PatchGeometry)0;
            geometry[id.x].winner = 0xffffffffu;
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
    if (key == EMPTY_PATCH_KEY)
    {
        return;
    }
    if (mode == MODE_SECOND)
    {
        const uint found = FindPatchSlot(patches, key);
        if (found != INVALID_PATCH_SLOT && geometry[found].winner == id.x)
        {
            PatchGeometry point_on_patch;
            point_on_patch.position = surface.position;
            point_on_patch.winner = 0xffffffffu;
            point_on_patch.normal = surface.normal;
            point_on_patch.padding1 = 0.0f;
            geometry[found] = point_on_patch;
        }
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
    // 同じパッチのサンプルのうち番号が最小のものが代表点になる（書き込みは MODE_SECOND）。
    InterlockedMin(geometry[slot].winner, id.x);
}

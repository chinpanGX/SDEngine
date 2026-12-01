// SCGI の Evict。kEvictAfterFrames より長く画面に映っていないパッチを、表から外す。
#include "SurfaceCacheCommon.hlsli"

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    if (id.x >= GetPatchCapacity(patches))
    {
        return;
    }
    const PatchEntry entry = patches[id.x];
    if (IsLivePatchKey(entry.key) && frame_index - entry.last_seen_frame > kEvictAfterFrames)
    {
        patches[id.x].key = GetTombstonePatchKey();
        patches[id.x].reserved = TOMBSTONE_PATCH_TAG;
    }
}

// SCGI の Schedule（FR-GI-03）。生きているパッチを数え、このフレームに更新するパッチを patch_budget 個まで選ぶ。
#include "SurfaceCacheCommon.hlsli"

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    RWStructuredBuffer<uint> counters = ResourceDescriptorHeap[counter_uav];
    if (mode == MODE_RESET)
    {
        if (id.x == 0)
        {
            counters[COUNTER_PREVIOUS_LIVE] = counters[COUNTER_LIVE];
            counters[COUNTER_LIVE] = 0;
            counters[COUNTER_UPDATE] = 0;
        }
        return;
    }
    if (id.x >= kPatchTableCapacity)
    {
        return;
    }
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    const PatchEntry entry = patches[id.x];
    if (!IsLivePatchKey(entry.key))
    {
        return;
    }
    uint live;
    InterlockedAdd(counters[COUNTER_LIVE], 1u, live);
    if (frame_index - entry.last_seen_frame > kEvictAfterFrames)
    {
        return;
    }
    // shortcut: 優先度で並べず、前のフレームの数から決めた周期で順番に回す、
    // 見えているパッチの更新が遅いと分かったら、画面に映る数と最後に更新したフレームで並べる
    const uint budget = max(patch_budget, 1u);
    const uint period = max((counters[COUNTER_PREVIOUS_LIVE] + budget - 1) / budget, 1u);
    if ((id.x + frame_index) % period != 0)
    {
        return;
    }
    uint index;
    InterlockedAdd(counters[COUNTER_UPDATE], 1u, index);
    if (index < patch_budget)
    {
        RWStructuredBuffer<uint> update_list = ResourceDescriptorHeap[update_list_uav];
        update_list[index] = id.x;
    }
}

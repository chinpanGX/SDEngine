// SCGI のキャッシュの compute（Allocate、Schedule、Trace、Evict）が共有する定義（FR-GI-03）。
#ifndef SDENGINE_SURFACE_CACHE_COMMON_HLSLI
#define SDENGINE_SURFACE_CACHE_COMMON_HLSLI
#include "SurfaceCacheKey.h"
#include "SurfaceCacheTypes.h"

// 並びは SurfaceCachePassConstants（SurfaceCachePassConstants.h）と同じ。
cbuffer SurfaceCacheConstants : register(b0)
{
    uint patch_table_uav;
    uint geometry_uav;
    uint counter_uav;
    uint update_list_uav;
    uint sample_buffer_srv;
    uint sample_total;
    uint tlas_index;
    uint instance_table_index;
    uint material_table_index;
    uint light_table_index;
    uint light_count;
    uint sampler_index;
    uint sky_sh_index;
    uint frame_index;
    uint mode;
    uint ray_count;
    float3 camera_position;
    float clipmap_size;
    float temporal_smoothing;
    uint distance_fallback;
    uint patch_budget;
    uint seed;
};

static const uint MODE_DEFAULT = 0;
// Allocate は表を空にし、Schedule はカウンタをフレームの初めの値にする。
static const uint MODE_RESET = 1;

static const uint COUNTER_LIVE = 0;
static const uint COUNTER_PREVIOUS_LIVE = 1;
static const uint COUNTER_UPDATE = 2;
static const uint COUNTER_COUNT = 16;

static const uint INVALID_PATCH_SLOT = 0xffffffffu;
// PatchEntry::reserved は、スロットを取った印（キーから作る 32 bit の値）。0 は空、TOMBSTONE_PATCH_TAG は捨てた跡。
static const uint TOMBSTONE_PATCH_TAG = 0xffffffffu;

// パッチの代表点（最後に書いたサンプル）。並びは SurfaceCache.cpp の PatchGeometry と同じ。
struct PatchGeometry
{
    float3 position;
    float padding0;
    float3 normal;
    float padding1;
};

// 並びは SurfaceCache.h の SurfaceCacheSample と同じ。
struct SurfaceCacheSample
{
    float3 position;
    float distance;
    float3 normal;
    uint valid;
};

bool IsLivePatchKey(uint64_t key)
{
    return key != kEmptyPatchKey && key != GetTombstonePatchKey();
}

// 位置と法線からキーを作る。クリップマップの外なら kEmptyPatchKey。
uint64_t MakePatchKeyAt(float3 position, float3 normal)
{
    const float3 offset = abs(position - camera_position);
    const uint level = SelectClipmapLevel(max(offset.x, max(offset.y, offset.z)), clipmap_size);
    if (level >= kClipmapLevelCount)
    {
        return kEmptyPatchKey;
    }
    const float cell_size = GetPatchCellSize(level, clipmap_size);
    // セルの境目に乗った面が、誤差で 2 つのセルに分かれないように、法線の向きへ 1/4 セルずらす。
    const float3 shifted = position + normal * (cell_size * 0.25f);
    const int3 cell = int3(GetPatchCellCoordinate(shifted.x, cell_size), GetPatchCellCoordinate(shifted.y, cell_size),
                           GetPatchCellCoordinate(shifted.z, cell_size));
    return MakePatchKey(level, cell, SelectNormalOctant(normal.x, normal.y, normal.z));
}

uint MakePatchTag(uint64_t key)
{
    const uint tag = (uint(key) * 0x9e3779b1u) ^ (uint(key >> 32) * 0x85ebca6bu);
    return clamp(tag, 1u, 0xfffffffeu);
}

uint FindPatchSlot(RWStructuredBuffer<PatchEntry> patches, uint64_t key)
{
    const uint hash = HashPatchKey(key);
    for (uint probe = 0; probe < kMaxProbeCount; ++probe)
    {
        const uint slot = (hash + probe) & (kPatchTableCapacity - 1);
        if (patches[slot].key == key)
        {
            return slot;
        }
        if (patches[slot].reserved == 0)
        {
            return INVALID_PATCH_SLOT;
        }
    }
    return INVALID_PATCH_SLOT;
}

// 同じディスパッチの中で、同じキーのスレッドは同じスロットを得る。created は、スロットを取ったスレッドだけ true。
// shortcut: スロットの取り合いは 32 bit の印で決める（別のキーが同じ印で同じ並びに当たると 1 つにまとまる）し、
// 捨てた跡のスロットは使い回さない、表が埋まるシーンが出たら 64 bit の CAS と表の作り直しにする
uint FindOrAllocatePatchSlot(RWStructuredBuffer<PatchEntry> patches, uint64_t key, out bool created)
{
    created = false;
    const uint tag = MakePatchTag(key);
    const uint hash = HashPatchKey(key);
    for (uint probe = 0; probe < kMaxProbeCount; ++probe)
    {
        const uint slot = (hash + probe) & (kPatchTableCapacity - 1);
        uint previous;
        InterlockedCompareExchange(patches[slot].reserved, 0u, tag, previous);
        if (previous == 0u)
        {
            created = true;
            return slot;
        }
        if (previous == tag)
        {
            return slot;
        }
    }
    return INVALID_PATCH_SLOT;
}

#endif

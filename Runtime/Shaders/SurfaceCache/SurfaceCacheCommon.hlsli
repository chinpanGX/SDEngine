#pragma once

// SCGI のキャッシュの compute（Allocate、Schedule、Trace、Evict）が共有する定義。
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
// Allocate は代表点の書き込み、Trace は放射照度の反映（どちらも同じディスパッチ内の競合を避けるための 2 つ目）。
static const uint MODE_SECOND = 2;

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
    // 代表点に選ばれたサンプルの番号の最小値（Allocate の中だけで使う。普段は 0xffffffff）。
    uint winner;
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
    return key != EMPTY_PATCH_KEY && key != GetTombstonePatchKey();
}

// 位置と法線からキーを作る。クリップマップの外なら EMPTY_PATCH_KEY。
uint64_t MakePatchKeyAt(float3 position, float3 normal)
{
    const float3 offset = abs(position - camera_position);
    const uint level = SelectClipmapLevel(max(offset.x, max(offset.y, offset.z)), clipmap_size);
    if (level >= kClipmapLevelCount)
    {
        return EMPTY_PATCH_KEY;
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

// 墓石（reserved が TOMBSTONE_PATCH_TAG）では止まらず、先も探す。空き（reserved が 0）で止まる。
uint FindPatchSlot(RWStructuredBuffer<PatchEntry> patches, uint64_t key)
{
    const uint hash = HashPatchKey(key);
    const uint mask = GetPatchCapacity(patches) - 1;
    for (uint probe = 0; probe < kMaxProbeCount; ++probe)
    {
        const uint slot = (hash + probe) & mask;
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
// 先に読むだけの探索でキーを探す（墓石の先にある生きたパッチを、手前の墓石に二重に作らないため）。無ければ同じ順で、
// 空きと墓石のどちらも取れるスロットとみなして CAS で取る。Allocate の中ではスロットは空きか墓石から取られる向きに
// しか変わらないので、同じキーのスレッドは同じ順で最初に取れたスロットに集まる。
// shortcut: スロットの取り合いは 32 bit の印で決める（別のキーが同じ印で同じ並びに当たると 1 つにまとまる）、
// 印の衝突が見えたら 64 bit の CAS にする
uint FindOrAllocatePatchSlot(RWStructuredBuffer<PatchEntry> patches, uint64_t key, out bool created)
{
    created = false;
    const uint found = FindPatchSlot(patches, key);
    if (found != INVALID_PATCH_SLOT)
    {
        return found;
    }
    const uint tag = MakePatchTag(key);
    const uint hash = HashPatchKey(key);
    const uint mask = GetPatchCapacity(patches) - 1;
    for (uint probe = 0; probe < kMaxProbeCount; ++probe)
    {
        const uint slot = (hash + probe) & mask;
        uint previous;
        InterlockedCompareExchange(patches[slot].reserved, 0u, tag, previous);
        if (previous == TOMBSTONE_PATCH_TAG)
        {
            InterlockedCompareExchange(patches[slot].reserved, TOMBSTONE_PATCH_TAG, tag, previous);
            if (previous == TOMBSTONE_PATCH_TAG)
            {
                created = true;
                return slot;
            }
        }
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

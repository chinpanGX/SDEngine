#pragma once

// C++ と HLSL の両方からコンパイルできる、Surface Cache GI のパッチ 1 つ。
// 項目を足すときは、この構造体とサイズの static_assert だけを直す（予備の 4 bytes を先に使う）。
#ifdef __cplusplus
#include <cstdint>

#include "Core/Math.h"
#define SCT_UINT uint32_t
#define SCT_UINT64 uint64_t
#define SCT_FLOAT3 SDEngine::Float3
#else
#define SCT_UINT uint
#define SCT_UINT64 uint64_t
#define SCT_FLOAT3 float3
#endif

#ifdef __cplusplus
namespace SDEngine::RenderPipeline
{
#endif
    struct PatchEntry
    {
        // MakePatchKey の値。0 は空き（SurfaceCacheKey.h の EMPTY_PATCH_KEY）。
        SCT_UINT64 key;
        // 放射照度 E（RGB。Lambert の拡散は albedo * E / π）。
        SCT_FLOAT3 irradiance;
        // 蓄積したサンプル数 n（Trace の回数）。
        SCT_UINT sample_count;
        // 最後に見えたフレーム、最後に Trace したフレーム、確保したフレーム（Patch Age の表示に使う）。
        SCT_UINT last_seen_frame;
        SCT_UINT last_traced_frame;
        SCT_UINT allocated_frame;
        SCT_UINT reserved;
        // Trace が求めた放射照度。同じディスパッチ内の読み書きの競合を避けるため、次のディスパッチで irradiance
        // に混ぜる。
        SCT_FLOAT3 pending_irradiance;
        SCT_UINT reserved2;
    };
#ifdef __cplusplus
    static_assert(sizeof(PatchEntry) == 56);
}
#else
// パッチの表の容量（2 のべき乗）。Quality で変わるため、バッファの要素数から読む。
uint GetPatchCapacity(RWStructuredBuffer<PatchEntry> patches)
{
    uint count;
    uint stride;
    patches.GetDimensions(count, stride);
    return count;
}
#endif

#undef SCT_UINT
#undef SCT_UINT64
#undef SCT_FLOAT3

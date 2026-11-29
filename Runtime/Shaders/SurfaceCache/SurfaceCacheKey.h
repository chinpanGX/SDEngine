#pragma once

// C++ と HLSL の両方からコンパイルできる、Surface Cache GI のパッチのキーとハッシュ。 キー（64bit）: bit 0-2 法線の 8
// 方向、bit 3-4 クリップマップの段、bit 5-23 / 24-42 / 43-61 セルの x / y / z（符号付き 19bit）、 bit 62
// は有効の印（いつも 1。空きの 0 と墓石の全ビット 1 から区別する）。
#ifdef __cplusplus
#include <cmath>
#include <cstdint>

#include "Core/Math.h"
#define SCK_UINT uint32_t
#define SCK_INT int32_t
#define SCK_UINT64 uint64_t
#define SCK_INT3 SDEngine::Int3
#define SCK_INLINE inline
#define SCK_CONST inline constexpr
#define SCK_FLOOR std::floor
namespace SDEngine::RenderPipeline
{
#else
#define SCK_UINT uint
#define SCK_INT int
#define SCK_UINT64 uint64_t
#define SCK_INT3 int3
#define SCK_INLINE
#define SCK_CONST static const
#define SCK_FLOOR floor
#endif

    // クリップマップの段の数（段 0 が一番細かい）。
    SCK_CONST SCK_UINT kClipmapLevelCount = 4;
    // 法線が +Y（床の上向き）の方向の番号（SelectNormalOctant(0, 1, 0)）。
    SCK_CONST SCK_UINT kOctantUp = 2;
    // ハッシュ表の容量（2 のべき乗）と、線形探索の上限。
    SCK_CONST SCK_UINT kPatchTableCapacity = 1u << 18;
    SCK_CONST SCK_UINT kMaxProbeCount = 32;
    // 1 フレームに Trace するパッチの数の上限と、見えなくなってから消すまでのフレーム数。
    SCK_CONST SCK_UINT kDefaultPatchBudget = 16384;
    SCK_CONST SCK_UINT kEvictAfterFrames = 120;
    // 蓄積したサンプル数がこれ未満のパッチは、Warm Up のレイの数で Trace する。暫定（FR-GI-05 の決めたこと 4）。
    SCK_CONST SCK_UINT kWarmUpSampleThreshold = 16;
    // ルート定数の ray_count は、下位 16 bit がふだんのレイの数、上位 16 bit が Warm Up のレイの数。
    SCK_CONST SCK_UINT kRayCountShift = 16;
    SCK_CONST SCK_UINT kRayCountMask = 0xFFFFu;
    // Warm Up のレイの数の上限（Sample Count 16 × Warm Up Sample Multiplier 8）。
    SCK_CONST SCK_UINT kMaxWarmUpRayCount = 128;
    // 空きのスロットのキー。墓石（消したスロット）は全ビット 1（GetTombstonePatchKey）。
    SCK_CONST SCK_UINT64 kEmptyPatchKey = 0;

    struct PatchKeyParts
    {
        SCK_UINT level;
        SCK_INT3 cell;
        SCK_UINT octant;
    };

    // 64bit のキーを 32bit 2 本に分けた形（64bit の Interlocked が使えない所で使う）。
    struct PatchKey32x2
    {
        SCK_UINT low;
        SCK_UINT high;
    };

    SCK_INLINE SCK_UINT64 GetTombstonePatchKey()
    {
        return ~((SCK_UINT64)0);
    }

    SCK_INLINE SCK_UINT64 MakePatchKey(SCK_UINT level, SCK_INT3 cell, SCK_UINT octant)
    {
        const SCK_UINT64 x = (SCK_UINT64)(((SCK_UINT)cell.x) & 0x7ffffu);
        const SCK_UINT64 y = (SCK_UINT64)(((SCK_UINT)cell.y) & 0x7ffffu);
        const SCK_UINT64 z = (SCK_UINT64)(((SCK_UINT)cell.z) & 0x7ffffu);
        return (SCK_UINT64)(octant & 7u) | ((SCK_UINT64)(level & 3u) << 3) | (x << 5) | (y << 24) | (z << 43) |
               (((SCK_UINT64)1) << 62);
    }

    // 19bit の符号付きの値を 32bit に広げる。
    SCK_INLINE SCK_INT ExtendPatchCell(SCK_UINT64 bits)
    {
        const SCK_UINT shifted = ((SCK_UINT)(bits & 0x7ffffu)) << 13;
        return ((SCK_INT)shifted) >> 13;
    }

    SCK_INLINE PatchKeyParts DecodePatchKey(SCK_UINT64 key)
    {
        PatchKeyParts parts;
        parts.octant = (SCK_UINT)(key & 7u);
        parts.level = (SCK_UINT)((key >> 3) & 3u);
        parts.cell.x = ExtendPatchCell(key >> 5);
        parts.cell.y = ExtendPatchCell(key >> 24);
        parts.cell.z = ExtendPatchCell(key >> 43);
        return parts;
    }

    // MurmurHash3 の fmix64。下位 32bit を返す（呼ぶ側が容量 - 1 でマスクする）。
    SCK_INLINE SCK_UINT HashPatchKey(SCK_UINT64 key)
    {
        const SCK_UINT64 c1 = (((SCK_UINT64)0xff51afd7u) << 32) | (SCK_UINT64)0xed558ccdu;
        const SCK_UINT64 c2 = (((SCK_UINT64)0xc4ceb9feu) << 32) | (SCK_UINT64)0x1a85ec53u;
        SCK_UINT64 k = key;
        k ^= k >> 33;
        k *= c1;
        k ^= k >> 33;
        k *= c2;
        k ^= k >> 33;
        return (SCK_UINT)(k & 0xffffffffu);
    }

    SCK_INLINE PatchKey32x2 SplitPatchKey(SCK_UINT64 key)
    {
        PatchKey32x2 split;
        split.low = (SCK_UINT)(key & 0xffffffffu);
        split.high = (SCK_UINT)(key >> 32);
        return split;
    }

    SCK_INLINE SCK_UINT64 JoinPatchKey(PatchKey32x2 split)
    {
        return (((SCK_UINT64)split.high) << 32) | (SCK_UINT64)split.low;
    }

    SCK_INLINE SCK_UINT HashPatchKey32x2(PatchKey32x2 split)
    {
        return HashPatchKey(JoinPatchKey(split));
    }

    // 法線を、ワールドの軸から傾けた 3 本の軸 (2,2,-1)/3、(2,-1,2)/3、(-1,2,2)/3 との内積の符号で 8 方向に分ける
    // （bit 0、1、2 = それぞれの内積が負）。ワールドの軸の符号のままだと、角のセルで壁と床のような直交する面が
    // 同じキーにまとまり、照度が平均される。傾けると ±X、±Y、±Z は内積が ±1/3 か ±2/3 になり、6 つとも別の方向に入る。
    SCK_INLINE SCK_UINT SelectNormalOctant(float nx, float ny, float nz)
    {
        const float d0 = 2.0f * nx + 2.0f * ny - nz;
        const float d1 = 2.0f * nx - ny + 2.0f * nz;
        const float d2 = -nx + 2.0f * ny + 2.0f * nz;
        return (d0 < 0.0f ? 1u : 0u) | (d1 < 0.0f ? 2u : 0u) | (d2 < 0.0f ? 4u : 0u);
    }

    // カメラからの軸ごとの距離の最大（Chebyshev 距離）から段を選ぶ。段 l の範囲は 1 辺 size / 2^(3 - l) の立方体。
    // どの段にも入らなければ kClipmapLevelCount を返す。
    SCK_INLINE SCK_UINT SelectClipmapLevel(float axis_distance, float size)
    {
        float half_extent = size / 16.0f;
        for (SCK_UINT level = 0; level < kClipmapLevelCount; ++level)
        {
            if (axis_distance <= half_extent)
            {
                return level;
            }
            half_extent *= 2.0f;
        }
        return kClipmapLevelCount;
    }

    // セルの 1 辺（段 0 が size / 256、段ごとに 2 倍）。
    SCK_INLINE float GetPatchCellSize(SCK_UINT level, float size)
    {
        return size / 256.0f * (float)(1u << level);
    }

    // ワールド座標の 1 軸をセルの番号にする（ワールドに固定した格子）。
    SCK_INLINE SCK_INT GetPatchCellCoordinate(float position, float cell_size)
    {
        return (SCK_INT)SCK_FLOOR(position / cell_size);
    }

#ifdef __cplusplus
}
#endif

#undef SCK_UINT
#undef SCK_INT
#undef SCK_UINT64
#undef SCK_INT3
#undef SCK_INLINE
#undef SCK_CONST
#undef SCK_FLOOR

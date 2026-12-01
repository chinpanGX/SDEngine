// パストレーサの乱数（FR-GI-02）。C++ と HLSL の両方から読む。
// PCG のハッシュ（Jarzynski と Olano, "Hash Functions for GPU Rendering", 2020）を、状態の更新にも使う。
#ifndef SD_PATH_TRACER_RANDOM_H
#define SD_PATH_TRACER_RANDOM_H

#ifdef __cplusplus
#include <cstdint>
#define PT_UINT uint32_t
#define PT_INOUT_UINT uint32_t&
#define PT_INLINE inline
namespace SDEngine::RenderPipeline
{
#else
#define PT_UINT uint
#define PT_INOUT_UINT inout uint
#define PT_INLINE
#endif

    PT_INLINE PT_UINT PcgHash(PT_UINT value)
    {
        PT_UINT state = value * 747796405u + 2891336453u;
        PT_UINT word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
        return (word >> 22u) ^ word;
    }

    // 画素、サンプルの番号、seed から、そのサンプルの乱数の列の最初の状態を作る。
    PT_INLINE PT_UINT MakeSampleSeed(PT_UINT pixel_x, PT_UINT pixel_y, PT_UINT sample_index, PT_UINT seed)
    {
        return PcgHash(pixel_x + PcgHash(pixel_y + PcgHash(sample_index + PcgHash(seed))));
    }

    // 状態を進めて、[0, 1) の乱数を返す。上位 24 bit を使う（float の仮数に収まる）。
    PT_INLINE float NextRandomFloat(PT_INOUT_UINT state)
    {
        state = PcgHash(state);
        return float(state >> 8u) * (1.0f / 16777216.0f);
    }

#ifdef __cplusplus
}
#endif
#undef PT_UINT
#undef PT_INOUT_UINT
#undef PT_INLINE

#endif

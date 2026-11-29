#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    struct SurfaceCacheGlobalIllumination;

    // ブレンド済みの SCGI のオーバーライドから、パスに渡す値を決めたもの。
    // Quality が Custom でないときは、size、min_cell_size、sample_count、capacity、distance_fallback は Quality
    // の段の値。
    struct SurfaceCacheSettings
    {
        float size = 64.0f;
        // 一番細かいセルの 1 辺（size / 256）。
        float min_cell_size = 0.25f;
        uint32_t sample_count = 2;
        // パッチの数の上限。今の SurfaceCache は固定の kPatchTableCapacity で作るため、まだ使わない。
        uint32_t capacity = 1u << 18;
        bool distance_fallback = false;
        float intensity = 1.0f;
        float warmup_multiplier = 4.0f;
        float temporal_smoothing = 0.9f;
        uint32_t patch_budget = 16384;
    };

    // Quality が Custom のときだけ、Size、Sample Count、Distance Fallback の欄を使う。整数の欄は丸める。
    SurfaceCacheSettings ResolveSurfaceCacheSettings(const SurfaceCacheGlobalIllumination& gi);
}

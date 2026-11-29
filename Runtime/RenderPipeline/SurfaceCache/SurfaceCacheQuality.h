#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // SCGI の Quality（15_SurfaceCacheGI §3.5）。Custom は Volume の欄の値を使う（FR-GI-05）。
    enum class SurfaceCacheQuality : int32_t
    {
        Low,
        Medium,
        High,
        Custom,
    };

    // Quality ごとの値。min_cell_size は一番細かいセルの 1 辺で、いつも size / 256。
    struct SurfaceCacheQualityPreset
    {
        float size = 64.0f;
        float min_cell_size = 0.25f;
        uint32_t sample_count = 2;
        uint32_t capacity = 1u << 18;
        bool distance_fallback = false;
        // true なら表の値で固定する。false（Custom）なら Volume の欄の値を使う。
        bool is_fixed = true;
    };

    SurfaceCacheQualityPreset GetQualityPreset(SurfaceCacheQuality quality);
}

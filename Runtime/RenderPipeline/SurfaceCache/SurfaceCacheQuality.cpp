#include "pch.h"

#include "RenderPipeline/SurfaceCache/SurfaceCacheQuality.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // 15_SurfaceCacheGI §3.5 の表。最小セルは size / 256（SurfaceCacheKey.h の GetPatchCellSize の段 0）。
        constexpr SurfaceCacheQualityPreset MakePreset(float size, uint32_t sample_count, uint32_t capacity,
                                                       bool distance_fallback, bool is_fixed)
        {
            return SurfaceCacheQualityPreset{.size = size,
                                             .min_cell_size = size / 256.0f,
                                             .sample_count = sample_count,
                                             .capacity = capacity,
                                             .distance_fallback = distance_fallback,
                                             .is_fixed = is_fixed};
        }
    }

    SurfaceCacheQualityPreset GetQualityPreset(SurfaceCacheQuality quality)
    {
        switch (quality)
        {
        case SurfaceCacheQuality::Low:
            return MakePreset(128.0f, 1, 1u << 18, false, true);
        case SurfaceCacheQuality::High:
            return MakePreset(64.0f, 4, 1u << 19, true, true);
        case SurfaceCacheQuality::Custom:
            // 表の値は使わない。既定は Medium と同じで、呼ぶ側が Volume の欄の値で上書きする（FR-GI-05）。
            return MakePreset(64.0f, 2, 1u << 18, false, false);
        case SurfaceCacheQuality::Medium:
        default:
            return MakePreset(64.0f, 2, 1u << 18, false, true);
        }
    }
}

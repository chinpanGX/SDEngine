#include "pch.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheSettings.h"

#include <algorithm>
#include <cmath>

#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheQuality.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // 一番粗い段の 1 辺と、一番細かいセルの比（FR-GI-05 の決めたこと 6）。
        constexpr float SIZE_TO_MIN_CELL = 256.0f;

        uint32_t RoundToUint(float value)
        {
            return static_cast<uint32_t>(std::lround(std::max(value, 0.0f)));
        }
    }

    SurfaceCacheSettings ResolveSurfaceCacheSettings(const SurfaceCacheGlobalIllumination& gi)
    {
        const SurfaceCacheQualityPreset preset = GetQualityPreset(gi.quality.value);
        const bool custom = gi.quality.value == SurfaceCacheQuality::Custom;

        SurfaceCacheSettings settings;
        settings.size = custom ? gi.size.value : preset.size;
        settings.min_cell_size = custom ? gi.size.value / SIZE_TO_MIN_CELL : preset.min_cell_size;
        settings.sample_count = custom ? std::max(RoundToUint(gi.sample_count.value), 1u) : preset.sample_count;
        // Custom の容量は Custom の段（Medium と同じ 2^18。決めたこと 9）。
        settings.capacity = preset.capacity;
        settings.distance_fallback = custom ? gi.distance_fallback.value : preset.distance_fallback;
        settings.intensity = gi.intensity.value;
        settings.warmup_multiplier = gi.warm_up_sample_multiplier.value;
        settings.temporal_smoothing = gi.temporal_smoothing.value;
        settings.patch_budget = RoundToUint(gi.patch_budget.value);
        return settings;
    }
}

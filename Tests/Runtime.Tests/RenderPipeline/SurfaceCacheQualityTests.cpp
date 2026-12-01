#include <cstdint>

#include <doctest/doctest.h>

#include "RenderPipeline/SurfaceCache/SurfaceCacheQuality.h"

// SCGI の Quality プリセット（15_SurfaceCacheGI §3.5 の表）。GPU を使わない。
TEST_CASE("quality presets match the table in 15_SurfaceCacheGI section 3.5") // 受け入れ条件 3
{
    using namespace SDEngine::RenderPipeline;
    struct Expected
    {
        SurfaceCacheQuality quality;
        float size;
        float min_cell;
        uint32_t sample_count;
        uint32_t capacity;
        bool distance_fallback;
    };
    const Expected table[] = {
        {SurfaceCacheQuality::Low, 128.0f, 0.5f, 1, 1u << 18, false},
        {SurfaceCacheQuality::Medium, 64.0f, 0.25f, 2, 1u << 18, false},
        {SurfaceCacheQuality::High, 64.0f, 0.25f, 4, 1u << 19, true},
    };
    for (const Expected& expected : table)
    {
        const SurfaceCacheQualityPreset preset = GetQualityPreset(expected.quality);
        CHECK(preset.size == expected.size);
        CHECK(preset.min_cell_size == expected.min_cell); // = size / 256
        CHECK(preset.sample_count == expected.sample_count);
        CHECK(preset.capacity == expected.capacity);
        CHECK(preset.distance_fallback == expected.distance_fallback);
        CHECK(preset.is_fixed);
    }
    CHECK_FALSE(GetQualityPreset(SurfaceCacheQuality::Custom).is_fixed); // Custom は欄の値を使う（FR-GI-05）
}

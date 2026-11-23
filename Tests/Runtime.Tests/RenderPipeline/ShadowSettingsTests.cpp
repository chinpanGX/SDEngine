#include <doctest/doctest.h>

#include "RenderPipeline/Shadows/ShadowSettings.h"

TEST_CASE("shadow settings default to the S-10 values")
{
    const SDEngine::RenderPipeline::ShadowSettings settings;
    CHECK(settings.max_distance == 150.0f);
    CHECK(settings.cascade_count == 4);
    CHECK(settings.resolution == 2048);
    CHECK(settings.additional_light_tile_size == 512);
}

#include <cmath>

#include <doctest/doctest.h>

#include "Shaders/MToonOutline.h"

namespace
{
    // ビュー空間の点（カメラは原点、-z 向き）を、縦の画角 60 度、縦 1080 ピクセルで射影した画面の y（ピクセル）。
    float ProjectPixelY(float y, float distance)
    {
        const float tan_half = std::tan(30.0f * 3.14159265f / 180.0f);
        return y / (distance * tan_half) * 0.5f * 1080.0f;
    }
}

TEST_CASE("worldCoordinates moves the vertex by width factor x texture G along the normal in meters")
{
    const float3 offset = MToonOutlineOffsetWorld({0, 0, 1}, 0.01f, 0.5f);
    CHECK(offset.x == doctest::Approx(0.0f));
    CHECK(offset.y == doctest::Approx(0.0f));
    CHECK(offset.z == doctest::Approx(0.005f));
}

TEST_CASE("worldCoordinates width in pixels shrinks with distance")
{
    const float3 offset = MToonOutlineOffsetWorld({0, 1, 0}, 0.01f, 1.0f);
    const float near_pixels = ProjectPixelY(offset.y, 1.0f);
    const float far_pixels = ProjectPixelY(offset.y, 4.0f);
    CHECK(near_pixels > 0.0f);
    CHECK(far_pixels == doctest::Approx(near_pixels / 4.0f));
}

TEST_CASE("screenCoordinates keeps the same width in pixels at two camera distances")
{
    // 距離に依らない式なので、距離 1 m と 4 m のどちらでも、クリップ空間の w を掛けて割り戻したあとの NDC のずれが
    // 同じ。縦の大きさの割合 0.005 は、縦 1080 ピクセルで 5.4 ピクセル（NDC の縦は 2）。
    const float aspect = 16.0f / 9.0f;
    const float3 offset = MToonOutlineOffsetScreen({0, 1, 0}, 0.005f, 1.0f, aspect);
    CHECK(offset.x == doctest::Approx(0.0f));
    CHECK(offset.y * 0.5f * 1080.0f == doctest::Approx(5.4f));
    for (const float distance : {1.0f, 4.0f})
    {
        const float clip_w = distance;
        const float clip_offset = offset.y * clip_w;
        CHECK(clip_offset / clip_w * 0.5f * 1080.0f == doctest::Approx(5.4f));
    }
}

TEST_CASE("screenCoordinates width in pixels is the same in every direction and scales with texture G")
{
    const float aspect = 16.0f / 9.0f;
    const float3 offset = MToonOutlineOffsetScreen({0.6f, 0.8f, 0.3f}, 0.01f, 0.5f, aspect);
    const float pixel_x = offset.x * 0.5f * 1080.0f * aspect;
    const float pixel_y = offset.y * 0.5f * 1080.0f;
    CHECK(std::sqrt(pixel_x * pixel_x + pixel_y * pixel_y) == doctest::Approx(0.01f * 0.5f * 1080.0f));
    CHECK(pixel_x / pixel_y == doctest::Approx(0.6f / 0.8f));
}

TEST_CASE("none and BLEND do not draw the outline")
{
    using SDEngine::Asset::AlphaMode;
    using SDEngine::Asset::OutlineWidthMode;
    using SDEngine::RenderPipeline::ShouldDrawOutline;
    CHECK_FALSE(ShouldDrawOutline(OutlineWidthMode::None, AlphaMode::Opaque));
    CHECK_FALSE(ShouldDrawOutline(OutlineWidthMode::WorldCoordinates, AlphaMode::Blend));
    CHECK(ShouldDrawOutline(OutlineWidthMode::WorldCoordinates, AlphaMode::Opaque));
    CHECK(ShouldDrawOutline(OutlineWidthMode::ScreenCoordinates, AlphaMode::Mask));
}

#include <algorithm>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "RenderPipeline/Shadows/ShadowAtlas.h"

// シャドウアトラス（FR-RND-04）の割り当ての CPU のテスト。

namespace
{
    using namespace SDEngine::RenderPipeline;

    ShadowAtlasLightInput MakePoint(uint32_t index, float x)
    {
        ShadowAtlasLightInput light;
        light.light_index = index;
        light.is_point = true;
        light.position = {x, 3.0f, 0.0f};
        light.range = 10.0f;
        return light;
    }

    bool Overlaps(const ShadowAtlasTile& a, const ShadowAtlasTile& b)
    {
        return a.x < b.x + b.size && b.x < a.x + a.size && a.y < b.y + b.size && b.y < a.y + a.size;
    }
}

TEST_CASE("point lights take six tiles and the atlas keeps the lights nearest to the camera")
{
    const ShadowSettings settings;
    CHECK(GetMaxShadowAtlasTiles(settings) == 64);
    // 入りきらない数（11 灯 x 6 面 = 66 枚 > 64）の Point を、遠い順に並べて渡す。
    std::vector<ShadowAtlasLightInput> lights;
    for (uint32_t index = 0; index < 11; ++index)
    {
        lights.push_back(MakePoint(index, 100.0f - static_cast<float>(index) * 5.0f));
    }
    ShadowAtlas atlas;
    AllocateShadowAtlas(lights, {0.0f, 0.0f, 0.0f}, settings, atlas);

    // カメラに近い順の先頭 10 灯（x が小さい順 = 添字の大きい順）が残る。
    REQUIRE(atlas.lights.size() == 10);
    for (size_t order = 0; order < atlas.lights.size(); ++order)
    {
        CHECK(atlas.lights[order].light_index == 10 - order);
        CHECK(atlas.lights[order].tile_count == 6);
    }
    REQUIRE(atlas.tiles.size() == 60);
    for (const ShadowAtlasTile& tile : atlas.tiles)
    {
        CHECK(tile.size == settings.additional_light_tile_size);
        CHECK(tile.x + tile.size <= SHADOW_ATLAS_SIZE);
        CHECK(tile.y + tile.size <= SHADOW_ATLAS_SIZE);
    }
    for (size_t a = 0; a < atlas.tiles.size(); ++a)
    {
        for (size_t b = a + 1; b < atlas.tiles.size(); ++b)
        {
            CHECK_FALSE(Overlaps(atlas.tiles[a], atlas.tiles[b]));
        }
    }
}

TEST_CASE("spot lights take one tile and the atlas is reused without growing")
{
    const ShadowSettings settings;
    std::vector<ShadowAtlasLightInput> lights;
    for (uint32_t index = 0; index < 3; ++index)
    {
        ShadowAtlasLightInput spot = MakePoint(index, static_cast<float>(index));
        spot.is_point = false;
        spot.spot_direction = {0.0f, -1.0f, 0.0f};
        spot.spot_angle = 60.0f;
        lights.push_back(spot);
    }
    ShadowAtlas atlas;
    AllocateShadowAtlas(lights, {0.0f, 0.0f, 0.0f}, settings, atlas);
    REQUIRE(atlas.lights.size() == 3);
    CHECK(atlas.tiles.size() == 3);
    for (const ShadowAtlasLight& light : atlas.lights)
    {
        CHECK(light.tile_count == 1);
    }

    // 2 回目の割り当てで、配列の容量が増えない（毎フレームの確保をしない）。
    const size_t tile_capacity = atlas.tiles.capacity();
    const size_t light_capacity = atlas.lights.capacity();
    AllocateShadowAtlas(lights, {0.0f, 0.0f, 0.0f}, settings, atlas);
    CHECK(atlas.tiles.capacity() == tile_capacity);
    CHECK(atlas.lights.capacity() == light_capacity);
    CHECK(atlas.tiles.size() == 3);
}

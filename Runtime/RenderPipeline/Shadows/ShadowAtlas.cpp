#include "pch.h"

#include "RenderPipeline/Shadows/ShadowAtlas.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        constexpr float POINT_LIGHT_NEAR_PLANE = 0.1f;
        constexpr float DEGREES_TO_RADIANS = std::numbers::pi_v<float> / 180.0f;

        // Point の 6 面（+X、-X、+Y、-Y、+Z、-Z）の向きと上。
        struct CubeFace
        {
            Float3 direction;
            Float3 up;
        };
        constexpr CubeFace CUBE_FACES[6] = {
            {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},  {{-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
            {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}}, {{0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
            {{0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}},  {{0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}},
        };

        void AddTile(ShadowAtlas& atlas, uint32_t slot, uint32_t tile_size, uint32_t columns,
                     const ShadowAtlasLightInput& light, const Float3& direction, const Float3& up, float fov)
        {
            ShadowAtlasTile tile;
            tile.x = (slot % columns) * tile_size;
            tile.y = (slot / columns) * tile_size;
            tile.size = tile_size;
            const Float3 target = {light.position.x + direction.x, light.position.y + direction.y,
                                   light.position.z + direction.z};
            const Matrix4x4 view = MakeLookAtLH(light.position, target, up);
            const float far_plane = std::max(light.range, POINT_LIGHT_NEAR_PLANE * 2.0f);
            tile.view_projection =
                Multiply(view, MakePerspectiveReverseZ(fov, 1.0f, POINT_LIGHT_NEAR_PLANE, far_plane));
            tile.texel_size_at_unit_distance = 2.0f * std::tan(fov * 0.5f) / static_cast<float>(tile_size);
            tile.light_index = light.light_index;
            atlas.tiles.push_back(tile);
        }
    }

    uint32_t GetMaxShadowAtlasTiles(const ShadowSettings& settings) noexcept
    {
        const uint32_t per_side = SHADOW_ATLAS_SIZE / std::max(settings.additional_light_tile_size, 1u);
        return per_side * per_side;
    }

    void AllocateShadowAtlas(std::span<const ShadowAtlasLightInput> lights, const Float3& camera_position,
                             const ShadowSettings& settings, ShadowAtlas& atlas)
    {
        atlas.tiles.clear();
        atlas.lights.clear();
        atlas.order.clear();
        atlas.distances.clear();
        const uint32_t tile_size = std::max(settings.additional_light_tile_size, 1u);
        const uint32_t columns = SHADOW_ATLAS_SIZE / tile_size;
        const uint32_t capacity = columns * columns;

        for (const ShadowAtlasLightInput& light : lights)
        {
            const float dx = light.position.x - camera_position.x;
            const float dy = light.position.y - camera_position.y;
            const float dz = light.position.z - camera_position.z;
            atlas.distances.push_back(dx * dx + dy * dy + dz * dz);
            atlas.order.push_back(static_cast<uint32_t>(atlas.order.size()));
        }
        // 近い順。同じ距離は、渡された順（std::sort は確保しない）。
        std::sort(atlas.order.begin(), atlas.order.end(), [&atlas](uint32_t a, uint32_t b) {
            if (atlas.distances[a] != atlas.distances[b])
            {
                return atlas.distances[a] < atlas.distances[b];
            }
            return a < b;
        });

        uint32_t used = 0;
        for (const uint32_t order_index : atlas.order)
        {
            const ShadowAtlasLightInput& light = lights[order_index];
            const uint32_t needed = light.is_point ? 6u : 1u;
            if (used + needed > capacity)
            {
                // 入りきらない。これより遠いライトは、割り当てない。
                break;
            }
            atlas.lights.push_back({.light_index = light.light_index,
                                    .first_tile = static_cast<uint32_t>(atlas.tiles.size()),
                                    .tile_count = needed});
            if (light.is_point)
            {
                for (const CubeFace& face : CUBE_FACES)
                {
                    AddTile(atlas, used++, tile_size, columns, light, face.direction, face.up,
                            std::numbers::pi_v<float> * 0.5f);
                }
            }
            else
            {
                const float length = std::sqrt(light.spot_direction.x * light.spot_direction.x +
                                               light.spot_direction.y * light.spot_direction.y +
                                               light.spot_direction.z * light.spot_direction.z);
                const Float3 direction = length > 1e-8f
                                             ? Float3{light.spot_direction.x / length, light.spot_direction.y / length,
                                                      light.spot_direction.z / length}
                                             : Float3{0.0f, -1.0f, 0.0f};
                const Float3 up = std::abs(direction.y) > 0.99f ? Float3{0.0f, 0.0f, 1.0f} : Float3{0.0f, 1.0f, 0.0f};
                const float fov = std::clamp(light.spot_angle, 1.0f, 170.0f) * DEGREES_TO_RADIANS;
                AddTile(atlas, used++, tile_size, columns, light, direction, up, fov);
            }
        }
    }
}

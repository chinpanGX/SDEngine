#include "pch.h"
#include "Asset/BuiltinPrimitives.h"

#include <array>
#include <cmath>
#include <numbers>

namespace SDEngine::Asset
{
    namespace
    {
        // 既定のマテリアル（BuiltinAssets の材料の 0 番）で描く。
        constexpr uint32_t DEFAULT_MATERIAL_INDEX = 0;

        constexpr float CUBE_HALF_SIZE = 0.5f;

        constexpr uint32_t SPHERE_LONGITUDE_COUNT = 24;
        constexpr uint32_t SPHERE_LATITUDE_COUNT = 16;
        constexpr float SPHERE_RADIUS = 0.5f;

        constexpr uint32_t PLANE_CELL_COUNT = 10;
        constexpr float PLANE_SIZE = 10.0f;

        MeshData MakeMesh(std::string name, MeshPrimitive primitive)
        {
            primitive.material = DEFAULT_MATERIAL_INDEX;
            MeshData mesh;
            mesh.name = std::move(name);
            mesh.primitives.push_back(std::move(primitive));
            return mesh;
        }

        // 立方体の面 1 つ。外向きの法線 n と、面の上の軸 u、v（cross(u, v) = n）。
        struct CubeFace
        {
            Float3 normal;
            Float3 u;
            Float3 v;
        };

        Float3 Scale(const Float3& value, float factor)
        {
            return {value.x * factor, value.y * factor, value.z * factor};
        }

        Float3 Add(const Float3& a, const Float3& b)
        {
            return {a.x + b.x, a.y + b.y, a.z + b.z};
        }
    }

    MeshData CreateCubeMesh()
    {
        const std::array<CubeFace, 6> faces = {{
            {.normal = {1, 0, 0}, .u = {0, 1, 0}, .v = {0, 0, 1}},
            {.normal = {-1, 0, 0}, .u = {0, 0, 1}, .v = {0, 1, 0}},
            {.normal = {0, 1, 0}, .u = {0, 0, 1}, .v = {1, 0, 0}},
            {.normal = {0, -1, 0}, .u = {1, 0, 0}, .v = {0, 0, 1}},
            {.normal = {0, 0, 1}, .u = {1, 0, 0}, .v = {0, 1, 0}},
            {.normal = {0, 0, -1}, .u = {0, 1, 0}, .v = {1, 0, 0}},
        }};
        // 面の 4 つの角の (u, v) の符号。左手系で、表から見て時計回りになる順に三角形を作る
        // （cross(u, v) = 法線なので、(0, 2, 1) と (0, 3, 2)）。
        constexpr std::array<std::array<float, 2>, 4> CORNERS = {{{-1, -1}, {-1, 1}, {1, 1}, {1, -1}}};
        constexpr std::array<uint32_t, 6> CORNER_ORDER = {0, 2, 1, 0, 3, 2};

        MeshPrimitive primitive;
        primitive.vertices.reserve(24);
        primitive.indices.reserve(36);
        for (const CubeFace& face : faces)
        {
            const uint32_t first = static_cast<uint32_t>(primitive.vertices.size());
            for (const auto& [u_sign, v_sign] : CORNERS)
            {
                const Float3 position =
                    Scale(Add(Add(face.normal, Scale(face.u, u_sign)), Scale(face.v, v_sign)), CUBE_HALF_SIZE);
                primitive.vertices.push_back(
                    {.position = position, .normal = face.normal, .uv = {(u_sign + 1) / 2, (1 - v_sign) / 2}});
            }
            for (const uint32_t corner : CORNER_ORDER)
            {
                primitive.indices.push_back(first + corner);
            }
        }
        return MakeMesh("Cube", std::move(primitive));
    }

    MeshData CreateSphereMesh()
    {
        constexpr float PI = std::numbers::pi_v<float>;
        constexpr uint32_t COLUMNS = SPHERE_LONGITUDE_COUNT + 1;

        MeshPrimitive primitive;
        primitive.vertices.reserve(COLUMNS * (SPHERE_LATITUDE_COUNT + 1));
        // 緯度 0 が北極（+Y）、緯度 SPHERE_LATITUDE_COUNT が南極。経度は +X から +Z の向きへ増える。
        for (uint32_t latitude = 0; latitude <= SPHERE_LATITUDE_COUNT; ++latitude)
        {
            const float theta = PI * static_cast<float>(latitude) / static_cast<float>(SPHERE_LATITUDE_COUNT);
            for (uint32_t longitude = 0; longitude <= SPHERE_LONGITUDE_COUNT; ++longitude)
            {
                const float phi =
                    2.0f * PI * static_cast<float>(longitude) / static_cast<float>(SPHERE_LONGITUDE_COUNT);
                const Float3 normal = {std::sin(theta) * std::cos(phi), std::cos(theta),
                                       std::sin(theta) * std::sin(phi)};
                primitive.vertices.push_back(
                    {.position = Scale(normal, SPHERE_RADIUS),
                     .normal = normal,
                     .uv = {static_cast<float>(longitude) / static_cast<float>(SPHERE_LONGITUDE_COUNT),
                            static_cast<float>(latitude) / static_cast<float>(SPHERE_LATITUDE_COUNT)}});
            }
        }

        primitive.indices.reserve(3 * SPHERE_LONGITUDE_COUNT * (2 * SPHERE_LATITUDE_COUNT - 2));
        for (uint32_t latitude = 0; latitude < SPHERE_LATITUDE_COUNT; ++latitude)
        {
            for (uint32_t longitude = 0; longitude < SPHERE_LONGITUDE_COUNT; ++longitude)
            {
                const uint32_t a = latitude * COLUMNS + longitude;
                const uint32_t b = a + COLUMNS;
                const uint32_t c = a + 1;
                const uint32_t d = b + 1;
                // 極の行では、a と c（南極では b と d）が同じ点になるので、つぶれる三角形は作らない。
                if (latitude != 0)
                {
                    primitive.indices.insert(primitive.indices.end(), {a, c, b});
                }
                if (latitude != SPHERE_LATITUDE_COUNT - 1)
                {
                    primitive.indices.insert(primitive.indices.end(), {b, c, d});
                }
            }
        }
        return MakeMesh("Sphere", std::move(primitive));
    }

    MeshData CreatePlaneMesh()
    {
        constexpr uint32_t COLUMNS = PLANE_CELL_COUNT + 1;
        constexpr float STEP = PLANE_SIZE / static_cast<float>(PLANE_CELL_COUNT);

        MeshPrimitive primitive;
        primitive.vertices.reserve(COLUMNS * COLUMNS);
        // 添字は x が先、z が後。
        for (uint32_t x = 0; x < COLUMNS; ++x)
        {
            for (uint32_t z = 0; z < COLUMNS; ++z)
            {
                primitive.vertices.push_back(
                    {.position = {-PLANE_SIZE / 2 + STEP * static_cast<float>(x), 0.0f,
                                  -PLANE_SIZE / 2 + STEP * static_cast<float>(z)},
                     .normal = {0, 1, 0},
                     .uv = {static_cast<float>(x) / static_cast<float>(PLANE_CELL_COUNT),
                            1.0f - static_cast<float>(z) / static_cast<float>(PLANE_CELL_COUNT)}});
            }
        }

        primitive.indices.reserve(6 * PLANE_CELL_COUNT * PLANE_CELL_COUNT);
        for (uint32_t x = 0; x < PLANE_CELL_COUNT; ++x)
        {
            for (uint32_t z = 0; z < PLANE_CELL_COUNT; ++z)
            {
                const uint32_t v00 = x * COLUMNS + z;
                const uint32_t v01 = v00 + 1;
                const uint32_t v10 = v00 + COLUMNS;
                const uint32_t v11 = v10 + 1;
                // 左手系で、上（+Y）から見て時計回り。
                primitive.indices.insert(primitive.indices.end(), {v00, v01, v10, v10, v01, v11});
            }
        }
        return MakeMesh("Plane", std::move(primitive));
    }
}

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/RenderScene.h"

#include "DeferredTestFixture.h"

// Reflection Probe の 6 面キャプチャ（FR-RND-05 決めたこと）。真っ黒な環境の中、プローブの周りの 6
// 面の方向へ、少しずらして
// 球を置いて撮り、キューブの各面で、球の向きの画素だけが明るく、左右または上下を反転した向きの画素が暗いことを確かめる
// （面の向きと上下左右の確認）。

namespace
{
    using namespace SDEngine;
    using SDEngine::RenderPipeline::EnvironmentSizes;
    using SDEngine::Tests::DeferredFixture;

    constexpr uint32_t FACE_SIZE = EnvironmentSizes::CUBE;

    // Shaders/Sh9.hlsli の CubeTexelDirection（面 0 から 5 は +X -X +Y -Y +Z -Z、面の中の (x, y) は左上が (0, 0)）。
    Float3 TexelDirection(uint32_t face, uint32_t x, uint32_t y)
    {
        const float u = ((static_cast<float>(x) + 0.5f) / FACE_SIZE) * 2.0f - 1.0f;
        const float v = ((static_cast<float>(y) + 0.5f) / FACE_SIZE) * 2.0f - 1.0f;
        Float3 d;
        switch (face)
        {
        case 0:
            d = {1, -v, -u};
            break;
        case 1:
            d = {-1, -v, u};
            break;
        case 2:
            d = {u, 1, v};
            break;
        case 3:
            d = {u, -1, -v};
            break;
        case 4:
            d = {u, -v, 1};
            break;
        default:
            d = {-u, -v, -1};
            break;
        }
        const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        return {d.x / length, d.y / length, d.z / length};
    }

    float Dot(const Float3& a, const Float3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    Float3 Normalize(const Float3& v)
    {
        const float length = std::sqrt(Dot(v, v));
        return {v.x / length, v.y / length, v.z / length};
    }

    // 方向 d の周り（8 度以内）の画素の輝度（RGB の最大）の最大。球の見かけの半径（約 13
    // 度）より小さく、反転した向きの球とは重ならない。
    float LuminanceAt(const std::vector<float>& cube, const Float3& d)
    {
        const float cos_limit = std::cos(8.0f * 3.14159265f / 180.0f);
        float value = 0.0f;
        for (uint32_t face = 0; face < 6; ++face)
        {
            for (uint32_t y = 0; y < FACE_SIZE; ++y)
            {
                for (uint32_t x = 0; x < FACE_SIZE; ++x)
                {
                    if (Dot(TexelDirection(face, x, y), d) >= cos_limit)
                    {
                        const size_t base = (static_cast<size_t>(face) * FACE_SIZE * FACE_SIZE + y * FACE_SIZE + x) * 4;
                        value = std::max({value, cube[base], cube[base + 1], cube[base + 2]});
                    }
                }
            }
        }
        return value;
    }
}

TEST_CASE("Reflection Probe captures six faces with the cube face orientation") // FR-RND-05 Reflection Probe の撮影
{
    DeferredFixture fixture(64, 64);
    RenderPipeline::RenderScene scene;
    scene.uniform_environment = Float3{0, 0, 0};
    scene.camera =
        RenderPipeline::RenderCamera{.camera = RenderPipeline::Camera::LookAt({0, 0, -30}, {0, 0, -20}, {0, 1, 0})};
    scene.reflection_probes.push_back(
        {.box_center = {0, 0, 0}, .box_size = {40, 40, 40}, .capture_position = {0, 0, 0}});
    const auto guid = Guid::Parse("6a0000000000000000000000000000e1");
    REQUIRE(guid.has_value());

    // 面ごとに、軸方向 6、ほかの 2 軸へ 1.5 ずらした位置（符号は面ごとに変えて、4 つの象限をすべて使う）。
    const std::array<Float3, 6> positions = {
        {{6, 1.5f, 1.5f}, {-6, 1.5f, -1.5f}, {-1.5f, 6, 1.5f}, {1.5f, -6, -1.5f}, {1.5f, -1.5f, 6}, {-1.5f, 1.5f, -6}}};
    for (const Float3& position : positions)
    {
        RenderPipeline::RenderMeshItem item;
        item.world = Multiply(MakeScaling({1.5f, 1.5f, 1.5f}), MakeTranslation(position));
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::SPHERE_MESH;
        item.material_first = static_cast<uint32_t>(scene.materials.size());
        item.material_count = 1;
        scene.materials.push_back({.asset = {.guid = *guid, .file_id = 2100000}});
        scene.meshes.push_back(item);
        // 球の中心へ向かう方向の反対側（プローブ側）から照らす。
        scene.lights.push_back({.type = RenderPipeline::RenderLightType::Directional,
                                .to_light = Normalize({-position.x, -position.y, -position.z}),
                                .intensity = 3.0f});
    }

    (void)fixture.Render(scene);
    const std::vector<float> cube = fixture.ReadProbeCube(EnvironmentSizes::CUBE_TEXELS);
    REQUIRE(cube.size() == size_t{EnvironmentSizes::CUBE_TEXELS} * 4);

    for (size_t i = 0; i < positions.size(); ++i)
    {
        const Float3 d = Normalize(positions[i]);
        const float lit = LuminanceAt(cube, d);
        // 球の中心から、軸方向でない 2 成分を 1 つずつ反転した向き（左右、上下の反転）。
        const size_t axis = i / 2;
        std::array<float, 3> c = {d.x, d.y, d.z};
        float worst_mirror = 0.0f;
        for (size_t m = 0; m < 3; ++m)
        {
            if (m == axis)
            {
                continue;
            }
            std::array<float, 3> mirrored = c;
            mirrored[m] = -mirrored[m];
            worst_mirror = std::max(worst_mirror, LuminanceAt(cube, {mirrored[0], mirrored[1], mirrored[2]}));
        }
        LogInfo(std::format("probe face {}: lit {:e}, mirrored {:e}", i, lit, worst_mirror));
        CHECK(lit > 1e-3f);
        CHECK(worst_mirror < lit * 0.01f);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

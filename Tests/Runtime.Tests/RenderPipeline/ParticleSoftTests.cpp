#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"

// 粒と、後ろの不透明の物との境目のぼかし（Soft Particles）のテスト。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::FloatImage;
    using SDEngine::Tests::MaterialFileRef;

    constexpr const char* SOLID_GUID = "7b0200000000000000000000000002a5";
    constexpr const char* PLAIN_GUID = "7b0200000000000000000000000002a1";
    constexpr const char* BOARD_GUID = "7b02000000000000000000000000000c";
    constexpr const char* GLASS_GUID = "7b0200000000000000000000000000a2";
    constexpr int ALPHA = 0;
    constexpr int PREMULTIPLY = 1;
    constexpr int ADDITIVE = 2;
    constexpr int MULTIPLY = 3;
    constexpr float TOLERANCE = 0.02f;
    constexpr float BOARD_COLOR = 0.6f;
    const Color WHITE{1.0f, 1.0f, 1.0f, 1.0f};

    // カメラは (0, 0, -10) から +Z を向く。画角は 60 度。光は無い。
    RenderScene MakeScene()
    {
        RenderScene scene;
        scene.uniform_environment = Float3{0.0f, 0.0f, 0.0f};
        RenderCamera camera;
        camera.camera.position = {0.0f, 0.0f, -10.0f};
        scene.camera = camera;
        return scene;
    }

    void AddParticle(RenderScene& scene, const Vector3& position = {0.0f, 0.0f, 0.0f}, float size = 4.0f,
                     const Color& color = WHITE, const char* material = SOLID_GUID, float max_screen_size = 1.0f)
    {
        ParticleDrawData particle;
        particle.position = position;
        particle.width = size;
        particle.height = size;
        particle.color = color;
        ParticleBatch batch;
        batch.first_particle = static_cast<uint32_t>(scene.particles.size());
        batch.particle_count = 1;
        batch.material = MaterialFileRef(material);
        batch.max_screen_size = max_screen_size;
        batch.center = position;
        scene.particles.push_back(particle);
        scene.particle_batches.push_back(batch);
    }

    void AddCube(RenderScene& scene, const RenderMaterialRef& material, const Float3& position, float scale)
    {
        scene.materials.push_back(material);
        RenderMeshItem item;
        item.world = Multiply(MakeScaling({scale, scale, scale}), MakeTranslation(position));
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        item.material_first = static_cast<uint32_t>(scene.materials.size() - 1);
        item.material_count = 1;
        scene.meshes.push_back(item);
    }

    // 前の面が z = distance にあり、画面の全部を覆う箱を置く。
    void AddBoard(RenderScene& scene, float distance)
    {
        AddCube(scene, {.asset = MaterialFileRef(BOARD_GUID)}, {0.0f, 0.0f, distance + 10.0f}, 20.0f);
    }

    RenderScene MakeBoardScene(float distance)
    {
        RenderScene scene = MakeScene();
        AddBoard(scene, distance);
        return scene;
    }

    void PatchBoard(DeferredFixture& fixture, float emission)
    {
        const Asset::AssetGuid guid(*Guid::Parse(BOARD_GUID));
        REQUIRE(fixture.GetMaterials().PatchDocument(guid, "m_SavedProperties.m_Colors._BaseColor",
                                                     nlohmann::json::array({0.0f, 0.0f, 0.0f, 1.0f})));
        REQUIRE(fixture.GetMaterials().PatchDocument(guid, "m_SavedProperties.m_Colors._EmissionColor",
                                                     nlohmann::json::array({emission, emission, emission, 1.0f})));
    }

    // 箱の Scene Color を BOARD_COLOR にする。Emission と Scene Color の比（露出の係数）を、1 回描いて測る。
    void UseGrayBoard(DeferredFixture& fixture)
    {
        constexpr float PROBE = 1000.0f;
        PatchBoard(fixture, PROBE);
        const float measured = fixture.Render(MakeBoardScene(1.0f)).scene_color.At(200, 200, 0);
        REQUIRE(measured > 0.0f);
        PatchBoard(fixture, PROBE * BOARD_COLOR / measured);
    }

    void PatchBlend(DeferredFixture& fixture, int blend)
    {
        const Asset::AssetGuid guid(*Guid::Parse(SOLID_GUID));
        REQUIRE(fixture.particle_materials->PatchDocument(guid, "m_SavedProperties.m_Floats._Blend", blend));
        REQUIRE(fixture.particle_materials->PatchDocument(guid, "m_SavedProperties.m_Colors._EmissionColor",
                                                          nlohmann::json::array({0.0f, 0.0f, 0.0f, 1.0f})));
    }

    void PatchSoft(DeferredFixture& fixture, bool enabled, float near_fade, float far_fade)
    {
        const Asset::AssetGuid guid(*Guid::Parse(SOLID_GUID));
        auto& materials = *fixture.particle_materials;
        REQUIRE(materials.PatchDocument(guid, "m_SavedProperties.m_Floats._SoftParticlesEnabled", enabled ? 1 : 0));
        REQUIRE(materials.PatchDocument(guid, "m_SavedProperties.m_Floats._SoftParticlesNearFadeDistance", near_fade));
        REQUIRE(materials.PatchDocument(guid, "m_SavedProperties.m_Floats._SoftParticlesFarFadeDistance", far_fade));
    }

    void CheckColor(const FloatImage& image, uint32_t x, uint32_t y, const std::array<float, 3>& expected)
    {
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            CAPTURE(channel);
            CHECK(std::abs(image.At(x, y, channel) - expected[channel]) <= TOLERANCE);
        }
    }

    void CheckGray(const FloatImage& image, uint32_t x, uint32_t y, float expected)
    {
        CheckColor(image, x, y, {expected, expected, expected});
    }

    int64_t CountDepthPasses(const DeferredFixture& fixture)
    {
        return std::ranges::count(fixture.GetExecutedPassNames(), "ParticleDepth");
    }

    struct FadeCase
    {
        float distance;
        float expected;
    };
}

TEST_CASE("ParticleSoft: the fade")
{
    constexpr std::array<FadeCase, 6> CASES = {
        {{0.05f, 0.05f}, {0.25f, 0.25f}, {0.5f, 0.5f}, {0.75f, 0.75f}, {1.0f, 1.0f}, {2.0f, 1.0f}}};
    DeferredFixture fixture(400, 400);
    PatchBoard(fixture, 0.0f);
    PatchBlend(fixture, ALPHA);
    PatchSoft(fixture, true, 0.0f, 1.0f);
    for (const FadeCase& item : CASES)
    {
        CAPTURE(item.distance);
        RenderScene scene = MakeBoardScene(item.distance);
        AddParticle(scene);
        CheckGray(fixture.Render(scene).scene_color, 200, 200, item.expected);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleSoft: near and far")
{
    constexpr std::array<FadeCase, 4> CASES = {{{0.25f, 0.0f}, {0.5f, 0.0f}, {1.25f, 0.5f}, {2.0f, 1.0f}}};
    DeferredFixture fixture(400, 400);
    PatchBoard(fixture, 0.0f);
    PatchBlend(fixture, ALPHA);
    PatchSoft(fixture, true, 0.5f, 2.0f);
    for (const FadeCase& item : CASES)
    {
        CAPTURE(item.distance);
        RenderScene scene = MakeBoardScene(item.distance);
        AddParticle(scene);
        CheckGray(fixture.Render(scene).scene_color, 200, 200, item.expected);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// 隅では、カメラからの距離の差が、奥行きの差の 1.29 倍になる。距離で測ると 0.645 になる。
TEST_CASE("ParticleSoft: off the center")
{
    DeferredFixture fixture(400, 400);
    PatchBoard(fixture, 0.0f);
    PatchBlend(fixture, ALPHA);
    RenderScene scene = MakeBoardScene(0.5f);
    AddParticle(scene, {0.0f, 0.0f, 0.0f}, 14.0f, WHITE, SOLID_GUID, 2.0f);
    PatchSoft(fixture, false, 0.0f, 1.0f);
    CheckGray(fixture.Render(scene).scene_color, 399, 0, 1.0f);
    PatchSoft(fixture, true, 0.0f, 1.0f);
    CheckGray(fixture.Render(scene).scene_color, 399, 0, 0.5f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleSoft: the sky behind")
{
    DeferredFixture fixture(400, 400);
    PatchBlend(fixture, ALPHA);
    RenderScene scene = MakeScene();
    AddParticle(scene);
    PatchSoft(fixture, false, 0.0f, 1.0f);
    const FloatImage off = fixture.Render(scene).scene_color;
    PatchSoft(fixture, true, 0.0f, 1.0f);
    const FloatImage on = fixture.Render(scene).scene_color;
    CHECK(CountDepthPasses(fixture) == 1);
    CheckGray(on, 200, 200, 1.0f);
    CHECK(on.values == off.values);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleSoft: blend modes")
{
    // 奥行きの差が 0.5 のときの色。Alpha、Premultiply、Additive、Multiply の順。
    constexpr std::array<std::array<float, 3>, 4> EXPECTED = {
        {{0.55f, 0.425f, 0.8f}, {0.55f, 0.425f, 0.8f}, {0.85f, 0.725f, 1.1f}, {0.45f, 0.375f, 0.6f}}};
    DeferredFixture fixture(400, 400);
    UseGrayBoard(fixture);
    PatchSoft(fixture, true, 0.0f, 1.0f);
    const FloatImage board = fixture.Render(MakeBoardScene(0.01f)).scene_color;
    for (const int blend : {ALPHA, PREMULTIPLY, ADDITIVE, MULTIPLY})
    {
        CAPTURE(blend);
        PatchBlend(fixture, blend);
        RenderScene touching = MakeBoardScene(0.01f);
        AddParticle(touching, {0.0f, 0.0f, 0.0f}, 4.0f, {0.5f, 0.25f, 1.0f, 1.0f});
        CheckColor(fixture.Render(touching).scene_color, 200, 200,
                   {board.At(200, 200, 0), board.At(200, 200, 1), board.At(200, 200, 2)});
        RenderScene half = MakeBoardScene(0.5f);
        AddParticle(half, {0.0f, 0.0f, 0.0f}, 4.0f, {0.5f, 0.25f, 1.0f, 1.0f});
        CheckColor(fixture.Render(half).scene_color, 200, 200, EXPECTED[static_cast<size_t>(blend)]);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleSoft: a reversed range")
{
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    struct Case
    {
        float near_fade;
        float far_fade;
        // 奥行きの差が 0.5 と 1.5 のときの濃さ。
        std::array<float, 2> expected;
    };
    constexpr std::array<Case, 3> CASES = {{{1.0f, 0.0f, {0.0f, 1.0f}},
                                            {1.0f, 1.0f, {0.0f, 1.0f}},
                                            // 有限でない値は、既定値の 0 と 1 になる。
                                            {NOT_A_NUMBER, NOT_A_NUMBER, {0.5f, 1.0f}}}};
    constexpr std::array<float, 2> DISTANCES = {0.5f, 1.5f};
    DeferredFixture fixture(400, 400);
    PatchBoard(fixture, 0.0f);
    PatchBlend(fixture, ALPHA);
    for (const Case& item : CASES)
    {
        CAPTURE(item.near_fade);
        CAPTURE(item.far_fade);
        PatchSoft(fixture, true, item.near_fade, item.far_fade);
        for (size_t index = 0; index < DISTANCES.size(); ++index)
        {
            CAPTURE(index);
            RenderScene scene = MakeBoardScene(DISTANCES[index]);
            AddParticle(scene);
            const FloatImage image = fixture.Render(scene).scene_color;
            CheckGray(image, 200, 200, item.expected[index]);
            CHECK(std::ranges::none_of(image.values, [](float value) { return std::isnan(value); }));
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleSoft: off is the same image")
{
    // plain は、材質に 3 つの項目が無い。off は、項目があり、オフ。
    DeferredFixture plain(400, 400);
    DeferredFixture off(400, 400);
    UseGrayBoard(plain);
    UseGrayBoard(off);
    PatchSoft(off, false, 0.5f, 2.0f);
    for (const int blend : {ALPHA, PREMULTIPLY, ADDITIVE, MULTIPLY})
    {
        PatchBlend(plain, blend);
        PatchBlend(off, blend);
        for (const float alpha : {1.0f, 0.5f})
        {
            CAPTURE(blend);
            CAPTURE(alpha);
            RenderScene scene = MakeBoardScene(0.25f);
            AddParticle(scene, {0.0f, 0.0f, 0.0f}, 4.0f, {0.5f, 0.25f, 1.0f, alpha});
            const FloatImage expected = plain.Render(scene).scene_color;
            const FloatImage actual = off.Render(scene).scene_color;
            CHECK(expected.values == actual.values);
            CHECK(CountDepthPasses(plain) == 0);
            CHECK(CountDepthPasses(off) == 0);
        }
    }
    CHECK(plain.GetDebugMessageCount() == 0);
    CHECK(off.GetDebugMessageCount() == 0);
}

// 前のフレームで作った深度の写しを、あとのフレームに持ち越さない。
TEST_CASE("ParticleSoft: a plain frame after a soft frame")
{
    DeferredFixture fixture(400, 400);
    DeferredFixture reference(400, 400);
    for (DeferredFixture* target : {&fixture, &reference})
    {
        PatchBoard(*target, 0.0f);
        PatchBlend(*target, ALPHA);
    }
    RenderScene with_particle = MakeBoardScene(0.5f);
    AddParticle(with_particle);
    RenderScene with_glass = MakeBoardScene(0.5f);
    AddCube(with_glass, {.asset = MaterialFileRef(GLASS_GUID)}, {0.0f, 0.0f, -4.0f}, 1.0f);

    PatchSoft(fixture, true, 0.0f, 1.0f);
    PatchSoft(reference, false, 0.0f, 1.0f);
    (void)fixture.Render(with_particle);
    (void)reference.Render(with_particle);
    CHECK(CountDepthPasses(fixture) == 1);

    CHECK(fixture.Render(with_glass).scene_color.values == reference.Render(with_glass).scene_color.values);
    CHECK(CountDepthPasses(fixture) == 0);

    PatchSoft(fixture, false, 0.0f, 1.0f);
    CHECK(fixture.Render(with_particle).scene_color.values == reference.Render(with_particle).scene_color.values);
    CHECK(CountDepthPasses(fixture) == 0);
    CHECK(fixture.GetDebugMessageCount() == 0);
    CHECK(reference.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleSoft: one depth pass")
{
    DeferredFixture fixture(400, 400);
    PatchBoard(fixture, 0.0f);
    PatchBlend(fixture, ALPHA);
    MToonMaterialGpu toon;
    toon.blend = true;
    toon.transparent_with_z_write = true;
    const uint32_t toon_index = fixture.AddToonMaterial(toon);
    RenderScene scene = MakeBoardScene(0.25f);
    AddCube(scene, {.model = DeferredFixture::BUILTIN_MODEL, .material = toon_index, .mtoon = true},
            {0.0f, 3.0f, -1.0f}, 1.0f);
    AddParticle(scene, {-3.0f, 0.0f, 0.0f}, 2.0f);
    AddParticle(scene, {3.0f, 0.0f, 0.0f}, 2.0f);
    AddParticle(scene, {0.0f, 0.0f, 0.0f}, 2.0f, WHITE, PLAIN_GUID);

    PatchSoft(fixture, false, 0.0f, 1.0f);
    const FloatImage off = fixture.Render(scene).scene_color;
    PatchSoft(fixture, true, 0.0f, 1.0f);
    const FloatImage on = fixture.Render(scene).scene_color;
    CHECK(CountDepthPasses(fixture) == 1);
    // ぼかす 2 つの中心。
    CheckGray(off, 96, 200, 1.0f);
    CheckGray(on, 96, 200, 0.25f);
    CheckGray(on, 304, 200, 0.25f);
    // ぼかさない部品は、画面の x 165 から 235 にある。
    REQUIRE(off.At(200, 200, 0) > 0.5f);
    uint32_t changed = 0;
    for (uint32_t y = 160; y < 240; ++y)
    {
        for (uint32_t x = 160; x < 240; ++x)
        {
            changed += on.At(x, y, 0) == off.At(x, y, 0) ? 0 : 1;
        }
    }
    CHECK(changed == 0);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <span>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/SrgbConversion.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/PostProcess/Overrides/ColorAdjustments.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// 粒の色の式（重ね方、Emission、露出、空気遠近）と、ほかの描画との順のテスト。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::DeferredFrame;
    using SDEngine::Tests::FloatImage;
    using SDEngine::Tests::MaterialFileRef;

    constexpr const char* SOLID_GUID = "7b0200000000000000000000000002a5";
    // 既定の絵を使う材質。Alpha、Premultiply、Additive、Multiply の順。
    constexpr std::array<const char*, 4> BLEND_GUIDS = {
        "7b0200000000000000000000000002a1", "7b0200000000000000000000000002a2", "7b0200000000000000000000000002a3",
        "7b0200000000000000000000000002a4"};
    constexpr const char* BOARD_GUID = "7b02000000000000000000000000000c";
    constexpr const char* GRAY_GUID = "7b02000000000000000000000000000a";
    constexpr const char* GLASS_GUID = "7b0200000000000000000000000000a2";
    constexpr float TOLERANCE = 1.0f / 255.0f;

    // カメラは (0, 0, -10) から +Z を向く。画角は 60 度。
    RenderScene MakeScene()
    {
        RenderScene scene;
        // 板の Emission だけで背景の色を決めるため、環境の光を消す。
        scene.uniform_environment = Float3{0.0f, 0.0f, 0.0f};
        RenderCamera camera;
        camera.camera.position = {0.0f, 0.0f, -10.0f};
        scene.camera = camera;
        return scene;
    }

    void AddParticle(RenderScene& scene, const Vector3& position, float size, const Color& color,
                     const char* material = SOLID_GUID)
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
        batch.max_screen_size = 1.0f;
        // ほかの半透明との前後は、部品の中心で決まる。
        batch.center = position;
        scene.particles.push_back(particle);
        scene.particle_batches.push_back(batch);
    }

    void AddCube(RenderScene& scene, const char* material, const Float3& position, float scale)
    {
        scene.materials.push_back({.asset = MaterialFileRef(material)});
        RenderMeshItem item;
        item.world = Multiply(MakeScaling({scale, scale, scale}), MakeTranslation(position));
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        item.material_first = static_cast<uint32_t>(scene.materials.size() - 1);
        item.material_count = 1;
        scene.meshes.push_back(item);
    }

    // 画像なしの粒の材質の、重ね方（0〜3）と Emission（リニア）を決める。前の条件の値を残さない。
    void PatchParticle(DeferredFixture& fixture, int blend, float emission)
    {
        const Asset::AssetGuid guid(*Guid::Parse(SOLID_GUID));
        REQUIRE(fixture.particle_materials->PatchDocument(guid, "m_SavedProperties.m_Floats._Blend", blend));
        REQUIRE(fixture.particle_materials->PatchDocument(guid, "m_SavedProperties.m_Colors._EmissionColor",
                                                          nlohmann::json::array({emission, emission, emission, 1.0f})));
    }

    void PatchBoard(DeferredFixture& fixture, float emission)
    {
        const Asset::AssetGuid guid(*Guid::Parse(BOARD_GUID));
        REQUIRE(fixture.GetMaterials().PatchDocument(guid, "m_SavedProperties.m_Colors._BaseColor",
                                                     nlohmann::json::array({0.0f, 0.0f, 0.0f, 1.0f})));
        REQUIRE(fixture.GetMaterials().PatchDocument(guid, "m_SavedProperties.m_Colors._EmissionColor",
                                                     nlohmann::json::array({emission, emission, emission, 1.0f})));
    }

    // 粒の奥に、Scene Color が target（リニア）になる板を置いたシーン。カメラの背景の色は、深度の無い画素を最後に
    // 塗って粒を消すので、使わない。
    RenderScene MakeBoardScene(DeferredFixture& fixture, float target)
    {
        RenderScene scene = MakeScene();
        AddCube(scene, BOARD_GUID, {0.0f, 0.0f, 30.0f}, 40.0f);
        if (target <= 0.0f)
        {
            PatchBoard(fixture, 0.0f);
            return scene;
        }
        // Emission と Scene Color の比（露出の係数）を、1 回描いて測る。
        constexpr float PROBE = 1000.0f;
        PatchBoard(fixture, PROBE);
        const float measured = fixture.Render(scene).scene_color.At(200, 200, 0);
        REQUIRE(measured > 0.0f);
        PatchBoard(fixture, PROBE * target / measured);
        return scene;
    }

    Color ParticleColor(float alpha)
    {
        return {SrgbToLinear(0.5f), SrgbToLinear(0.8f), SrgbToLinear(0.25f), alpha};
    }

    void CheckOutput(const FloatImage& output, uint32_t x, uint32_t y, const std::array<int, 3>& expected,
                     int tolerance = 1)
    {
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            CAPTURE(channel);
            const int value = static_cast<int>(std::lround(output.At(x, y, channel) * 255.0f));
            CHECK(std::abs(value - expected[channel]) <= tolerance);
        }
    }

    VolumeInput Global(const VolumeProfile& profile)
    {
        VolumeInput input;
        input.mode = VolumeMode::Global;
        input.profile = &profile;
        input.weight = 1.0f;
        return input;
    }

    // トーンマップを止めて、画面の色を Scene Color のままにする。post_exposure は、Post Exposure の段。
    // profile と stack は、描くあいだ生かしておく。
    void UsePlainOutput(DeferredFixture& fixture, VolumeProfile& profile, VolumeStack& stack,
                        float post_exposure = 0.0f)
    {
        auto& tonemapping = profile.Add<Tonemapping>();
        tonemapping.mode.value = TonemappingMode::None;
        tonemapping.mode.override_state = true;
        if (post_exposure != 0.0f)
        {
            auto& adjustments = profile.Add<ColorAdjustments>();
            adjustments.post_exposure.value = post_exposure;
            adjustments.post_exposure.override_state = true;
        }
        const VolumeInput input = Global(profile);
        VolumeManager manager;
        manager.Update(stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
        fixture.volume_stack = &stack;
    }

    // 照明が掛けた露出の係数。
    float ReadExposure(DeferredFixture& fixture)
    {
        const std::vector<uint32_t> words = fixture.ReadExposureWords();
        REQUIRE(words.size() > 1);
        float value = 0.0f;
        std::memcpy(&value, &words[1], sizeof(value));
        return value;
    }
}

TEST_CASE("ParticleRenderer: blend modes")
{
    // sRGB の 0〜255。重ね方、Emission（無し、0.2）、透明度（1、0.5、0）の順。
    constexpr std::array<std::array<std::array<std::array<int, 3>, 3>, 2>, 4> EXPECTED = {{
        {{{{{128, 204, 64}, {141, 181, 119}, {153, 153, 153}}}, {{{137, 209, 82}, {145, 184, 124}, {153, 153, 153}}}}},
        {{{{{128, 204, 64}, {165, 226, 126}, {193, 246, 164}}}, {{{137, 209, 82}, {171, 231, 135}, {199, 250, 170}}}}},
        {{{{{193, 246, 164}, {175, 207, 158}, {153, 153, 153}}},
          {{{199, 250, 170}, {178, 209, 162}, {153, 153, 153}}}}},
        {{{{{74, 121, 34}, {121, 138, 113}, {153, 153, 153}}}, {{{80, 124, 46}, {124, 141, 117}, {153, 153, 153}}}}},
    }};
    constexpr std::array<float, 3> ALPHAS = {1.0f, 0.5f, 0.0f};
    DeferredFixture fixture(400, 400);
    VolumeProfile profile;
    VolumeStack stack;
    UsePlainOutput(fixture, profile, stack);
    const RenderScene base = MakeBoardScene(fixture, SrgbToLinear(0.6f));
    for (int blend = 0; blend < 4; ++blend)
    {
        for (int emission = 0; emission < 2; ++emission)
        {
            PatchParticle(fixture, blend, emission == 0 ? 0.0f : SrgbToLinear(0.2f));
            for (size_t alpha = 0; alpha < ALPHAS.size(); ++alpha)
            {
                RenderScene scene = base;
                AddParticle(scene, {0.0f, 0.0f, 0.0f}, 2.0f, ParticleColor(ALPHAS[alpha]));
                const DeferredFrame frame = fixture.Render(scene);
                CAPTURE(blend);
                CAPTURE(emission);
                CAPTURE(alpha);
                // Multiply の Emission 0.2、透明度 0.5 は、式の値が実測より最大 1.6 暗い。
                const int tolerance = blend == 3 && emission == 1 && alpha == 1 ? 2 : 1;
                CheckOutput(frame.output, 200, 200, EXPECTED[blend][emission][alpha], tolerance);
                CheckOutput(frame.output, 20, 20, {153, 153, 153});
            }
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: emission and particle color")
{
    DeferredFixture fixture(400, 400);
    VolumeProfile profile;
    VolumeStack stack;
    UsePlainOutput(fixture, profile, stack);
    const RenderScene base = MakeBoardScene(fixture, 0.0f);
    struct Case
    {
        Color color;
        std::array<int, 3> expected;
    };
    // Emission には、粒の色を掛けず、透明度を掛ける。
    const std::array<Case, 4> cases = {{{ParticleColor(1.0f), {137, 209, 82}},
                                        {ParticleColor(0.5f), {99, 153, 58}},
                                        {{0.0f, 0.0f, 0.0f, 1.0f}, {51, 51, 51}},
                                        {{0.0f, 0.0f, 0.0f, 0.0f}, {0, 0, 0}}}};
    for (const int blend : {0, 2})
    {
        PatchParticle(fixture, blend, SrgbToLinear(0.2f));
        for (size_t index = 0; index < cases.size(); ++index)
        {
            RenderScene scene = base;
            AddParticle(scene, {0.0f, 0.0f, 0.0f}, 2.0f, cases[index].color);
            const DeferredFrame frame = fixture.Render(scene);
            CAPTURE(blend);
            CAPTURE(index);
            if (index < 3)
            {
                CheckOutput(frame.output, 200, 200, cases[index].expected);
                continue;
            }
            // 黒は、色の調整の LUT を通ると、画面で 0 にならない。そのため、Scene Color の 0 と、粒の無い画素との
            // 一致で確かめる。
            for (uint32_t channel = 0; channel < 3; ++channel)
            {
                CHECK(frame.scene_color.At(200, 200, channel) == 0.0f);
                CHECK(frame.output.At(200, 200, channel) == frame.output.At(20, 20, channel));
            }
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: the default texture has no square edge")
{
    DeferredFixture fixture(400, 400);
    VolumeProfile profile;
    VolumeStack stack;
    UsePlainOutput(fixture, profile, stack);
    const RenderScene base = MakeBoardScene(fixture, SrgbToLinear(0.6f));
    for (size_t blend = 0; blend < BLEND_GUIDS.size(); ++blend)
    {
        RenderScene scene = base;
        AddParticle(scene, {0.0f, 0.0f, 0.0f}, 2.0f, {1.0f, 1.0f, 1.0f, 1.0f}, BLEND_GUIDS[blend]);
        const DeferredFrame frame = fixture.Render(scene);
        CAPTURE(blend);
        // 四角は、画素 165〜235 に乗る。
        CheckOutput(frame.output, 167, 167, {153, 153, 153});
        CheckOutput(frame.output, 233, 233, {153, 153, 153});
        if (blend < 3)
        {
            CHECK(frame.output.At(200, 200, 0) > 163.0f / 255.0f);
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: sorted with other transparent draws")
{
    DeferredFixture fixture(400, 400);
    PatchParticle(fixture, 0, 0.0f);
    RenderScene glass = MakeScene();
    AddCube(glass, GLASS_GUID, {0.0f, 0.0f, 0.0f}, 2.0f);
    const DeferredFrame glass_only = fixture.Render(glass);
    RenderScene with_back = glass;
    AddParticle(with_back, {0.0f, 0.0f, 3.0f}, 1.5f, {1.0f, 0.0f, 0.0f, 1.0f});
    const DeferredFrame back = fixture.Render(with_back);
    RenderScene all = with_back;
    AddParticle(all, {0.0f, 0.0f, -3.0f}, 1.0f, {0.0f, 1.0f, 0.0f, 0.5f});
    const DeferredFrame front = fixture.Render(all);

    const auto pixel = [](const DeferredFrame& frame) {
        return std::array<float, 3>{frame.scene_color.At(200, 200, 0), frame.scene_color.At(200, 200, 1),
                                    frame.scene_color.At(200, 200, 2)};
    };
    const std::array<float, 3> behind_glass = pixel(back);
    // 奥の粒は、板の向こうに見える（板より先に描く）。粒をあとに描くと、赤そのままになる。
    CHECK(behind_glass[0] > pixel(glass_only)[0] + 0.05f);
    CHECK(std::abs(behind_glass[0] - 1.0f) + behind_glass[1] + behind_glass[2] > 0.02f);
    // 手前の粒は、板のあとに、半分の透明度で重なる。
    const std::array<float, 3> green = {0.0f, 1.0f, 0.0f};
    const std::array<float, 3> mixed = pixel(front);
    for (size_t channel = 0; channel < 3; ++channel)
    {
        CAPTURE(channel);
        CHECK(std::abs(mixed[channel] - (0.5f * green[channel] + 0.5f * behind_glass[channel])) <= TOLERANCE);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: post exposure darkens the screen")
{
    DeferredFixture fixture(400, 400);
    VolumeProfile profile;
    VolumeStack stack;
    UsePlainOutput(fixture, profile, stack);
    PatchParticle(fixture, 0, 0.0f);
    RenderScene scene = MakeBoardScene(fixture, 0.0f);
    AddParticle(scene, {0.0f, 0.0f, 0.0f}, 2.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    const DeferredFrame plain = fixture.Render(scene);
    CheckOutput(plain.output, 200, 200, {255, 255, 255});

    VolumeProfile darker_profile;
    VolumeStack darker_stack;
    UsePlainOutput(fixture, darker_profile, darker_stack, -2.0f);
    const DeferredFrame darker = fixture.Render(scene);
    CHECK(std::abs(darker.scene_color.At(200, 200, 0) - 1.0f) <= TOLERANCE);
    for (uint32_t channel = 0; channel < 3; ++channel)
    {
        CHECK(std::abs(SrgbToLinear(darker.output.At(200, 200, channel)) - 0.25f) <= 2.0f * TOLERANCE);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: probes and views without materials")
{
    struct Result
    {
        DeferredFrame frame;
        std::vector<float> cube;
    };
    const auto render = [](bool with_particle, bool use_materials) {
        DeferredFixture fixture(400, 400);
        fixture.use_particle_materials = use_materials;
        RenderScene scene = MakeScene();
        scene.reflection_probes.push_back(
            {.box_center = {0, 0, 0}, .box_size = {40, 40, 40}, .capture_position = {0, 0, 0}});
        // キューブの初めの面（+X）に写る物。メインのビューの中心には掛からない。
        AddCube(scene, GRAY_GUID, {6.0f, 1.5f, 1.5f}, 3.0f);
        scene.lights.push_back(
            {.type = RenderLightType::Directional, .to_light = {-1.0f, 0.0f, 0.0f}, .intensity = 3.0f});
        if (with_particle)
        {
            AddParticle(scene, {0.0f, 0.0f, 6.0f}, 3.0f, {1.0f, 1.0f, 1.0f, 1.0f});
        }
        Result result;
        result.frame = fixture.Render(scene);
        result.cube = fixture.ReadProbeCube(4096);
        CHECK(fixture.GetDebugMessageCount() == 0);
        return result;
    };
    const Result without = render(false, true);
    const Result with = render(true, true);
    const Result no_cache = render(true, false);
    // 撮影には、粒を写さない。
    CHECK(std::ranges::any_of(without.cube, [](float value) { return value > 0.0f; }));
    CHECK(with.cube == without.cube);
    CHECK(with.frame.scene_color.At(200, 200, 0) > 0.5f);
    CHECK(without.frame.scene_color.At(200, 200, 0) < 0.5f);
    CHECK(no_cache.frame.scene_color.values == without.frame.scene_color.values);
    CHECK(no_cache.frame.output.values == without.frame.output.values);
}

TEST_CASE("ParticleRenderer: the jitter matches the depth")
{
    DeferredFixture fixture(400, 400);
    PatchParticle(fixture, 0, 0.0f);
    RenderScene scene = MakeScene();
    scene.camera->anti_aliasing = AntiAliasingMode::TemporalAntiAliasing;
    scene.camera->previous_camera = scene.camera->camera;
    AddCube(scene, GRAY_GUID, {0.0f, 0.0f, 10.0f}, 8.0f);
    // 左の縁が、画素 200 の中心に来る。ジッタで、粒が掛かるフレームと掛からないフレームに分かれる。
    AddParticle(scene, {2.0144f, 0.0f, 0.0f}, 4.0f, {1.0f, 0.0f, 0.0f, 1.0f});
    int particle_frames = 0;
    constexpr int JITTER_CYCLE = 8;
    for (int index = 0; index < JITTER_CYCLE; ++index)
    {
        const DeferredFrame frame = fixture.Render(scene);
        particle_frames += frame.scene_color.At(200, 200, 0) > 0.5f ? 1 : 0;
    }
    CHECK(particle_frames > 0);
    CHECK(particle_frames < JITTER_CYCLE);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

namespace
{
    constexpr float PARTICLE_DISTANCE = 20000.0f;
    // 画面の幅の 0.3（画角 60 度、縦横の比 1）。
    const float DISTANT_SIZE = 0.3f * 2.0f * PARTICLE_DISTANCE * std::tan(0.5235988f);

    // カメラは原点で +Z を向く。昼の露出（EV100 で 14）。30 km 先に板を置く。
    RenderScene MakeAerialScene(const VolumeProfile& profile)
    {
        RenderScene scene;
        RenderCamera camera;
        camera.camera.far_plane = 50000.0f;
        camera.aperture = 1.0f;
        camera.shutter_speed = 1.0f / 16384.0f;
        camera.iso = 100.0f;
        scene.camera = camera;
        scene.volumes.push_back(Global(profile));
        // 太陽が無いと、散乱光が 0 になる。
        scene.sun = RenderSun{.to_light = {0.0f, 0.5f, -0.866f}, .color = {1.0f, 1.0f, 1.0f}, .intensity = 100000.0f};
        AddCube(scene, GRAY_GUID, {0.0f, 0.0f, 60000.0f}, 60000.0f);
        return scene;
    }

    bool RanAerialPerspective(const DeferredFixture& fixture)
    {
        return std::ranges::count(fixture.GetExecutedPassNames(), "AerialPerspectiveLut") == 1;
    }
}

TEST_CASE("ParticleRenderer: aerial perspective")
{
    const auto profile =
        LoadVolumeProfile(Tests::FindRepositoryRoot() / "Tests/Scenes/test_aerial_perspective.volumeprofile");
    REQUIRE(profile.has_value());
    DeferredFixture fixture(400, 400);
    const RenderScene base = MakeAerialScene(*profile);
    const DeferredFrame empty = fixture.Render(base);
    REQUIRE(RanAerialPerspective(fixture));
    const std::array<float, 3> color = {0.5f, 0.8f, 0.25f};
    const Float3 sample = {200.5f / 400.0f, 200.5f / 400.0f, PARTICLE_DISTANCE / 1000.0f};
    for (int blend = 0; blend < 4; ++blend)
    {
        PatchParticle(fixture, blend, 0.0f);
        for (const float a : {1.0f, 0.5f, 0.0f})
        {
            RenderScene scene = base;
            AddParticle(scene, {0.0f, 0.0f, PARTICLE_DISTANCE}, DISTANT_SIZE, {color[0], color[1], color[2], a});
            const DeferredFrame frame = fixture.Render(scene);
            REQUIRE(RanAerialPerspective(fixture));
            const std::vector<Float4> lut = fixture.ReadAerialPerspective({&sample, 1});
            REQUIRE(lut.size() == 1);
            const float exposure = ReadExposure(fixture);
            const std::array<float, 3> scatter = {lut[0].x * exposure, lut[0].y * exposure, lut[0].z * exposure};
            const float transmittance = lut[0].w;
            CHECK(std::ranges::max(scatter) > 0.01f);
            for (uint32_t channel = 0; channel < 3; ++channel)
            {
                const float c = color[channel] * transmittance;
                const float s = scatter[channel];
                const float d = empty.scene_color.At(200, 200, channel);
                const std::array<float, 4> expected = {(c + s) * a + d * (1.0f - a), c + s * a + d * (1.0f - a),
                                                       (c + s) * a + d, d * (1.0f + (color[channel] - 1.0f) * a)};
                CAPTURE(blend);
                CAPTURE(a);
                CAPTURE(channel);
                CHECK(std::abs(frame.scene_color.At(200, 200, channel) - expected[static_cast<size_t>(blend)]) <=
                      TOLERANCE);
            }
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: no square edge in the distance")
{
    const auto profile =
        LoadVolumeProfile(Tests::FindRepositoryRoot() / "Tests/Scenes/test_aerial_perspective.volumeprofile");
    REQUIRE(profile.has_value());
    DeferredFixture fixture(400, 400);
    const RenderScene base = MakeAerialScene(*profile);
    const DeferredFrame empty = fixture.Render(base);
    REQUIRE(RanAerialPerspective(fixture));
    for (size_t blend = 0; blend < BLEND_GUIDS.size(); ++blend)
    {
        RenderScene scene = base;
        AddParticle(scene, {0.0f, 0.0f, PARTICLE_DISTANCE}, DISTANT_SIZE, {1.0f, 1.0f, 1.0f, 1.0f}, BLEND_GUIDS[blend]);
        const DeferredFrame frame = fixture.Render(scene);
        REQUIRE(RanAerialPerspective(fixture));
        CAPTURE(blend);
        float center_difference = 0.0f;
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            CAPTURE(channel);
            // 四角は、画素 140〜260 に乗る。
            CHECK(std::abs(frame.scene_color.At(142, 142, channel) - empty.scene_color.At(142, 142, channel)) <=
                  TOLERANCE);
            CHECK(std::abs(frame.scene_color.At(258, 258, channel) - empty.scene_color.At(258, 258, channel)) <=
                  TOLERANCE);
            center_difference +=
                std::abs(frame.scene_color.At(200, 200, channel) - empty.scene_color.At(200, 200, channel));
        }
        if (blend < 3)
        {
            CHECK(center_difference > 2.0f * TOLERANCE);
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

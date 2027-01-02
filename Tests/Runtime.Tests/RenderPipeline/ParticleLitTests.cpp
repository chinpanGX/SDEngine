#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/TextureImage.h"
#include "Common/TestFiles.h"
#include "Core/Assert.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/ParticleRenderTestHelpers.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"

// 光を受ける粒の材質（Particles/Lit）のテスト。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::DeferredFrame;
    using SDEngine::Tests::MakeParticle;
    using SDEngine::Tests::MaterialFileRef;
    using SDEngine::Tests::SOLID_GUID;
    using SDEngine::Tests::WHITE;
    using Rgb = std::array<float, 3>;

    constexpr const char* UNLIT_SHADER = "0406db5a14f94604a8c57ccfbc9f3b46";
    constexpr const char* LIT_SHADER = "b7839dad95683814aa64166edc107ae2";
    constexpr const char* BOARD_GUID = "7b02000000000000000000000000000c";
    constexpr const char* GLASS_GUID = "7b0200000000000000000000000000a2";
    constexpr const char* GRAY_GUID = "7b02000000000000000000000000000a";
    constexpr const char* NORMAL_MAP_GUID = "7b0200000000000000000000000002b2";
    constexpr float TILT = 0.7071f;
    constexpr Float3 FRONT = {0.0f, 0.0f, -1.0f};
    constexpr Float3 RIGHT_45 = {TILT, 0.0f, -TILT};
    constexpr Float3 LEFT_45 = {-TILT, 0.0f, -TILT};
    constexpr Float3 RIGHT_75 = {0.9659f, 0.0f, -0.2588f};
    constexpr Float3 BACK = {0.0f, 0.0f, 1.0f};

    // 粒と板に同じ値を入れる。条件ごとに全部の項目を書き、前の条件の値を残さない。
    struct Surface
    {
        int blend = 0;
        Color base{1.0f, 1.0f, 1.0f, 1.0f};
        Float3 emission{0.0f, 0.0f, 0.0f};
        float metallic = 0.0f;
        float smoothness = 0.0f;
        bool use_normal_map = false;
        float bump_scale = 1.0f;
        bool use_soft_particles = false;
    };

    void SetParticle(DeferredFixture& fixture, const Surface& surface, const char* shader = LIT_SHADER)
    {
        const std::string normal = surface.use_normal_map
                                       ? std::format("{{fileID: 2800000, guid: {}, type: 3}}", NORMAL_MAP_GUID)
                                       : "{fileID: 0}";
        const std::string yaml =
            std::format("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!21 &2100000\nMaterial:\n"
                        "  m_Shader: {{fileID: 4800000, guid: {}, type: 3}}\n"
                        "  m_SavedProperties:\n"
                        "    m_TexEnvs:\n"
                        "    - _BumpMap:\n"
                        "        m_Texture: {}\n"
                        "    m_Floats:\n"
                        "    - _Blend: {}\n"
                        "    - _Metallic: {}\n"
                        "    - _Smoothness: {}\n"
                        "    - _BumpScale: {}\n"
                        "    - _SoftParticlesEnabled: {}\n"
                        "    - _SoftParticlesNearFadeDistance: 0\n"
                        "    - _SoftParticlesFarFadeDistance: 1\n"
                        "    m_Colors:\n"
                        "    - _BaseColor: {{r: {}, g: {}, b: {}, a: {}}}\n"
                        "    - _EmissionColor: {{r: {}, g: {}, b: {}, a: 1}}\n",
                        shader, normal, surface.blend, surface.metallic, surface.smoothness, surface.bump_scale,
                        surface.use_soft_particles ? 1 : 0, surface.base.r, surface.base.g, surface.base.b,
                        surface.base.a, surface.emission.x, surface.emission.y, surface.emission.z);
        REQUIRE(fixture.particle_materials->SetDocument(Asset::AssetGuid(*Guid::Parse(SOLID_GUID)), yaml));
    }

    void PatchLit(DeferredFixture& fixture, const char* material, const std::string& path, const nlohmann::json& value)
    {
        REQUIRE(fixture.GetMaterials().PatchDocument(Asset::AssetGuid(*Guid::Parse(material)),
                                                     "m_SavedProperties." + path, value));
    }

    void SetGlass(DeferredFixture& fixture, const Surface& surface)
    {
        PatchLit(fixture, GLASS_GUID, "m_Colors._BaseColor",
                 nlohmann::json::array({surface.base.r, surface.base.g, surface.base.b, surface.base.a}));
        PatchLit(fixture, GLASS_GUID, "m_Floats._Metallic", surface.metallic);
        PatchLit(fixture, GLASS_GUID, "m_Floats._Smoothness", surface.smoothness);
    }

    // 影と背景だけに使う不透明の板。光を受けず、Emission だけで色が決まる。
    void SetBlackBoard(DeferredFixture& fixture, float emission)
    {
        PatchLit(fixture, BOARD_GUID, "m_Colors._BaseColor", nlohmann::json::array({0.0f, 0.0f, 0.0f, 1.0f}));
        PatchLit(fixture, BOARD_GUID, "m_Colors._EmissionColor",
                 nlohmann::json::array({emission, emission, emission, 1.0f}));
    }

    // カメラは (0, 0, -10) から +Z を向く。露出の係数は exposure。
    RenderScene MakeDarkScene(float exposure = 1.0f)
    {
        RenderScene scene = Tests::MakeScene();
        scene.uniform_environment = Float3{0.0f, 0.0f, 0.0f};
        scene.camera->aperture = 1.0f;
        scene.camera->iso = 100.0f;
        scene.camera->shutter_speed = 1.2f * exposure;
        return scene;
    }

    RenderLight Sun(const Float3& to_light, bool cast_shadows = false)
    {
        return {.type = RenderLightType::Directional,
                .to_light = to_light,
                .intensity = 1.0f,
                .cast_shadows = cast_shadows};
    }

    RenderLight Point()
    {
        return {.type = RenderLightType::Point, .position = {1.0f, 1.0f, -2.0f}, .intensity = 75.398f};
    }

    RenderLight ShadowPoint()
    {
        return {.type = RenderLightType::Point,
                .position = {3.0f, 0.0f, -3.0f},
                .intensity = 226.195f,
                .cast_shadows = true};
    }

    // 板と比べるときの光。0 が太陽の正面、1 が太陽の右 45 度、2 が点の光、3 が環境光。
    constexpr std::array<float, 4> LIGHT_LEVELS = {1.01f, 0.715f, 0.82f, 0.5f};

    void AddLight(RenderScene& scene, size_t light)
    {
        if (light == 3)
        {
            scene.uniform_environment = Float3{0.5f, 0.5f, 0.5f};
            return;
        }
        scene.lights.push_back(light == 2 ? Point() : Sun(light == 0 ? FRONT : RIGHT_45));
    }

    void AddParticle(RenderScene& scene, const ParticleDrawData& particle)
    {
        Tests::AddBatch(scene, std::span(&particle, 1), SOLID_GUID);
        scene.particle_batches.back().center = particle.position;
    }

    void AddParticle(RenderScene& scene, const Color& color = WHITE)
    {
        AddParticle(scene, MakeParticle({0.0f, 0.0f, 0.0f}, 4.0f, 4.0f, color));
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

    // 前の面が、原点に置いた大きさ 4 の粒とちょうど重なる。
    void AddGlass(RenderScene& scene)
    {
        AddCube(scene, GLASS_GUID, {0.0f, 0.0f, 2.0f}, 4.0f);
    }

    // 太陽の右 45 度か、点の光と、粒への光を遮る箱。
    void AddShadow(RenderScene& scene, bool use_point, bool with_box)
    {
        scene.lights.push_back(use_point ? ShadowPoint() : Sun(RIGHT_45, true));
        if (with_box)
        {
            const float distance = use_point ? 1.5f : 2.5f;
            AddCube(scene, BOARD_GUID, {distance, 0.0f, -distance}, use_point ? 1.0f : 1.5f);
        }
    }

    Rgb ReadPixel(const DeferredFrame& frame, uint32_t x = 200, uint32_t y = 200)
    {
        return {frame.scene_color.At(x, y, 0), frame.scene_color.At(x, y, 1), frame.scene_color.At(x, y, 2)};
    }

    void CheckColor(const Rgb& color, const Rgb& expected, float tolerance)
    {
        for (size_t channel = 0; channel < color.size(); ++channel)
        {
            CAPTURE(channel);
            CHECK(std::abs(color[channel] - expected[channel]) <= tolerance);
        }
    }

    void CheckGray(const Rgb& color, float expected, float tolerance = 0.02f)
    {
        CheckColor(color, {expected, expected, expected}, tolerance);
    }

    float ReadExposure(DeferredFixture& fixture)
    {
        const std::vector<uint32_t> words = fixture.ReadExposureWords();
        REQUIRE(words.size() > 1);
        float value = 0.0f;
        std::memcpy(&value, &words[1], sizeof(value));
        return value;
    }

    // 粒と板を別々の画像に描いて比べ、板の色を返す。
    Rgb CompareWithGlass(DeferredFixture& fixture, const RenderScene& base, float floor = 0.002f)
    {
        RenderScene particle = base;
        AddParticle(particle);
        const Rgb drawn = ReadPixel(fixture.Render(particle));
        RenderScene glass = base;
        AddGlass(glass);
        const Rgb expected = ReadPixel(fixture.Render(glass));
        for (size_t channel = 0; channel < drawn.size(); ++channel)
        {
            CAPTURE(channel);
            CHECK(std::abs(drawn[channel] - expected[channel]) <= std::max(floor, 0.002f * expected[channel]));
        }
        return expected;
    }

    // 全部の画素が、右へ 30 度傾いた法線の画像。リニアとして渡す。
    void UseNormalMap(DeferredFixture& fixture)
    {
        fixture.on_frame_begin = [&fixture, is_done = false]() mutable {
            if (std::exchange(is_done, true))
            {
                return;
            }
            Asset::TextureImage image{.width = 4, .height = 4};
            auto& mip = image.mips.emplace_back(4u, 4u);
            for (int pixel = 0; pixel < 16; ++pixel)
            {
                for (const int value : {191, 128, 238, 255})
                {
                    mip.pixels.push_back(static_cast<uint8_t>(value));
                }
            }
            auto uploaded = fixture.GetTextureUploader().Upload(image);
            REQUIRE(uploaded.has_value());
            fixture.GetMaterials().AddTexture(
                AssetRef{.guid = *Guid::Parse(NORMAL_MAP_GUID), .file_id = 2800000}, false,
                UploadedTexture{.texture = std::move(*uploaded), .info = {false, 4, 4, 1}});
        };
    }

    constexpr float AERIAL_DISTANCE = 20000.0f;
    constexpr float AERIAL_EXPOSURE = 1.0f / (1.2f * 16384.0f);

    // カメラは原点で +Z を向く。昼の露出。30 km 先に板を置く。
    RenderScene MakeAerialScene(const VolumeProfile& profile)
    {
        RenderScene scene;
        RenderCamera camera;
        camera.camera.far_plane = 50000.0f;
        camera.aperture = 1.0f;
        camera.shutter_speed = 1.0f / 16384.0f;
        camera.iso = 100.0f;
        scene.camera = camera;
        VolumeInput input;
        input.mode = VolumeMode::Global;
        input.profile = &profile;
        input.weight = 1.0f;
        scene.volumes.push_back(input);
        // 太陽が無いと、散乱光が 0 になる。
        scene.sun = RenderSun{.to_light = {0.0f, 0.5f, -0.866f}, .color = {1.0f, 1.0f, 1.0f}, .intensity = 100000.0f};
        AddCube(scene, GRAY_GUID, {0.0f, 0.0f, 60000.0f}, 60000.0f);
        return scene;
    }
}

TEST_CASE("ParticleLit: no light is dark")
{
    DeferredFixture fixture(400, 400);
    SetParticle(fixture, {});
    RenderScene scene = MakeDarkScene();
    AddParticle(scene);
    CheckGray(ReadPixel(fixture.Render(scene)), 0.0f, 0.0f);
    scene.lights.push_back(Sun(FRONT));
    CheckGray(ReadPixel(fixture.Render(scene)), 1.01f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: the same as a lit board")
{
    DeferredFixture fixture(400, 400);
    for (const float metallic : {0.0f, 1.0f})
    {
        for (const float smoothness : {0.0f, 0.8f})
        {
            const Surface surface{.base = {0.8f, 0.5f, 0.25f, 1.0f}, .metallic = metallic, .smoothness = smoothness};
            SetParticle(fixture, surface);
            SetGlass(fixture, surface);
            for (size_t light = 0; light < LIGHT_LEVELS.size(); ++light)
            {
                CAPTURE(metallic);
                CAPTURE(smoothness);
                CAPTURE(light);
                RenderScene scene = MakeDarkScene();
                AddLight(scene, light);
                CompareWithGlass(fixture, scene);
            }
        }
    }
    SetParticle(fixture, {});
    SetGlass(fixture, {});
    std::array<Rgb, 4> plain;
    for (const float exposure : {1.0f, 0.25f, 4.0f})
    {
        for (size_t light = 0; light < LIGHT_LEVELS.size(); ++light)
        {
            CAPTURE(exposure);
            CAPTURE(light);
            RenderScene scene = MakeDarkScene(exposure);
            AddLight(scene, light);
            const Rgb glass = CompareWithGlass(fixture, scene);
            CHECK(std::abs(ReadExposure(fixture) - exposure) <= 0.01f * exposure);
            CHECK(glass[0] > 0.1f);
            if (exposure == 1.0f)
            {
                plain[light] = glass;
                CheckGray(glass, LIGHT_LEVELS[light], 0.02f);
            }
            CheckGray(glass, plain[light][0] * exposure, 0.01f * plain[light][0] * exposure);
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: the diffuse model")
{
    DeferredFixture fixture(400, 400);
    SetParticle(fixture, {});
    SetGlass(fixture, {});
    RenderScene scene = MakeDarkScene();
    scene.lights.push_back(Sun(RIGHT_75));
    RenderScene particle = scene;
    AddParticle(particle);
    std::array<Rgb, 3> colors;
    constexpr std::array<DiffuseModel, 3> MODELS = {DiffuseModel::Lambert, DiffuseModel::Burley, DiffuseModel::Lambert};
    for (size_t index = 0; index < MODELS.size(); ++index)
    {
        CAPTURE(index);
        fixture.SetDiffuseModel(MODELS[index]);
        CompareWithGlass(fixture, scene);
        colors[index] = ReadPixel(fixture.Render(particle));
    }
    CHECK(colors[1][0] > colors[0][0] + 0.02f);
    CHECK(colors[2] == colors[0]);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: the sun turns")
{
    DeferredFixture fixture(400, 400);
    SetParticle(fixture, {});
    constexpr std::array<std::pair<Float3, float>, 3> CASES = {{{FRONT, 1.01f}, {RIGHT_45, 0.715f}, {BACK, 0.0f}}};
    for (const auto& [to_light, expected] : CASES)
    {
        CAPTURE(expected);
        RenderScene scene = MakeDarkScene();
        scene.lights.push_back(Sun(to_light));
        AddParticle(scene);
        CheckGray(ReadPixel(fixture.Render(scene)), expected);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: a reversed quad")
{
    DeferredFixture fixture(400, 400);
    SetParticle(fixture, {});
    RenderScene base = MakeDarkScene();
    base.lights.push_back(Sun(FRONT));
    constexpr std::array<std::array<float, 2>, 4> SIZES = {
        {{4.0f, 4.0f}, {-4.0f, 4.0f}, {4.0f, -4.0f}, {-4.0f, -4.0f}}};
    for (const auto& [width, height] : SIZES)
    {
        CAPTURE(width);
        CAPTURE(height);
        RenderScene scene = base;
        AddParticle(scene, MakeParticle({0.0f, 0.0f, 0.0f}, width, height, WHITE));
        CheckGray(ReadPixel(fixture.Render(scene)), 1.01f);
    }
    for (const float length_scale : {1.0f, -1.0f})
    {
        CAPTURE(length_scale);
        RenderScene scene = base;
        ParticleDrawData particle = MakeParticle({2.0f * length_scale, 0.0f, 0.0f}, 4.0f, 4.0f, WHITE);
        particle.velocity = {1.0f, 0.0f, 0.0f};
        particle.size = 4.0f;
        AddParticle(scene, particle);
        scene.particle_batches.back().render_mode = ParticleRenderMode::Stretch;
        scene.particle_batches.back().length_scale = length_scale;
        CheckGray(ReadPixel(fixture.Render(scene)), 1.01f);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: shadows")
{
    DeferredFixture fixture(400, 400);
    SetParticle(fixture, {});
    SetBlackBoard(fixture, 0.0f);
    for (const bool use_point : {false, true})
    {
        CAPTURE(use_point);
        std::array<float, 2> colors{};
        for (const bool with_box : {false, true})
        {
            RenderScene scene = MakeDarkScene();
            AddShadow(scene, use_point, with_box);
            AddParticle(scene);
            colors[with_box ? 1 : 0] = ReadPixel(fixture.Render(scene))[0];
        }
        CHECK(colors[0] > 0.5f);
        CHECK(colors[1] <= 0.05f * colors[0]);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: the particle color")
{
    DeferredFixture fixture(400, 400);
    SetParticle(fixture, {.base = {0.5f, 1.0f, 1.0f, 1.0f}});
    RenderScene scene = MakeDarkScene();
    scene.lights.push_back(Sun(FRONT));
    AddParticle(scene, Tests::RED);
    // 0.01 は、色によらない鏡面の分。
    CheckColor(ReadPixel(fixture.Render(scene)), {0.51f, 0.01f, 0.01f}, 0.005f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: a normal map")
{
    DeferredFixture fixture(400, 400);
    UseNormalMap(fixture);
    struct Case
    {
        float scale;
        Float3 to_light;
        float expected;
        float tolerance;
    };
    constexpr std::array<Case, 4> CASES = {{{1.0f, RIGHT_45, 0.97f, 0.03f},
                                            {1.0f, LEFT_45, 0.26f, 0.03f},
                                            {0.0f, RIGHT_45, 0.715f, 0.02f},
                                            {0.0f, LEFT_45, 0.715f, 0.02f}}};
    // 画像は、フレームの中でしか送れない。材質が引かれる前に送っておく。
    fixture.Render(MakeDarkScene());
    for (size_t index = 0; index < CASES.size(); ++index)
    {
        CAPTURE(index);
        const Case& item = CASES[index];
        SetParticle(fixture, {.use_normal_map = true, .bump_scale = item.scale});
        RenderScene scene = MakeDarkScene();
        scene.lights.push_back(Sun(item.to_light));
        AddParticle(scene);
        CheckGray(ReadPixel(fixture.Render(scene)), item.expected, item.tolerance);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: a mesh particle")
{
    DeferredFixture fixture(400, 400);
    SetParticle(fixture, {});
    RenderScene scene = MakeDarkScene();
    scene.lights.push_back(Sun(LEFT_45));
    ParticleDrawData particle = MakeParticle({0.0f, 0.0f, 0.0f}, 2.0f, 2.0f, WHITE);
    particle.size = 2.0f;
    particle.rotation = 0.7853982f;
    AddParticle(scene, particle);
    ParticleBatch& batch = scene.particle_batches.back();
    batch.render_mode = ParticleRenderMode::Mesh;
    batch.render_alignment = ParticleRenderAlignment::World;
    batch.model = DeferredFixture::BUILTIN_MODEL;
    batch.mesh = DeferredFixture::CUBE_MESH;
    const DeferredFrame frame = fixture.Render(scene);
    CHECK(ReadPixel(frame, 180, 200)[0] > 0.9f);
    CHECK(ReadPixel(frame, 220, 200)[0] <= 0.02f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: blend modes")
{
    constexpr Rgb COLOR = {0.81f, 0.51f, 0.26f};
    DeferredFixture fixture(400, 400);
    SetBlackBoard(fixture, 0.6f);
    RenderScene scene = MakeDarkScene();
    scene.lights.push_back(Sun(FRONT));
    AddCube(scene, BOARD_GUID, {0.0f, 0.0f, 30.0f}, 40.0f);
    const Rgb behind = ReadPixel(fixture.Render(scene));
    // 板には、鏡面の光も入る。
    REQUIRE(behind[0] > 0.5f);
    AddParticle(scene);
    for (int blend = 0; blend < 4; ++blend)
    {
        CAPTURE(blend);
        SetParticle(fixture, {.blend = blend, .base = {0.8f, 0.5f, 0.25f, 0.5f}});
        Rgb expected{};
        for (size_t channel = 0; channel < expected.size(); ++channel)
        {
            const float c = COLOR[channel];
            const float d = behind[channel];
            expected[channel] = std::array{c * 0.5f + d * 0.5f, c + d * 0.5f, c * 0.5f + d,
                                           d * (1.0f + (c - 1.0f) * 0.5f)}[static_cast<size_t>(blend)];
        }
        CheckColor(ReadPixel(fixture.Render(scene)), expected, 0.01f);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: aerial perspective")
{
    const auto profile =
        LoadVolumeProfile(Tests::FindRepositoryRoot() / "Tests/Scenes/test_aerial_perspective.volumeprofile");
    REQUIRE(profile.has_value());
    DeferredFixture fixture(400, 400);
    const RenderScene base = MakeAerialScene(*profile);
    const Rgb behind = ReadPixel(fixture.Render(base));
    constexpr Rgb COLOR = {2.0f, 1.0f, 0.5f};
    const Float3 sample = {200.5f / 400.0f, 200.5f / 400.0f, AERIAL_DISTANCE / 1000.0f};
    for (int blend = 0; blend < 4; ++blend)
    {
        for (const float a : {1.0f, 0.5f, 0.0f})
        {
            CAPTURE(blend);
            CAPTURE(a);
            // 黒い金属は、光を受けても光らない。色を、Emission だけで決める。
            SetParticle(fixture, {.blend = blend,
                                  .base = {0.0f, 0.0f, 0.0f, a},
                                  .emission = {COLOR[0] / AERIAL_EXPOSURE, COLOR[1] / AERIAL_EXPOSURE,
                                               COLOR[2] / AERIAL_EXPOSURE},
                                  .metallic = 1.0f});
            RenderScene scene = base;
            AddParticle(scene, MakeParticle({0.0f, 0.0f, AERIAL_DISTANCE}, 7000.0f, 7000.0f, WHITE));
            const Rgb drawn = ReadPixel(fixture.Render(scene));
            const std::vector<Float4> lut = fixture.ReadAerialPerspective({&sample, 1});
            REQUIRE(lut.size() == 1);
            const float exposure = ReadExposure(fixture);
            const Rgb scatter = {lut[0].x * exposure, lut[0].y * exposure, lut[0].z * exposure};
            const float t = lut[0].w;
            CHECK(std::ranges::max(scatter) > 0.01f);
            Rgb expected{};
            float wrong_difference = 0.0f;
            for (size_t channel = 0; channel < expected.size(); ++channel)
            {
                const float c = COLOR[channel];
                const float s = scatter[channel];
                const float d = behind[channel];
                expected[channel] =
                    std::array{(c * t + s) * a + d * (1.0f - a), c * t + s * a + d * (1.0f - a), (c * t + s) * a + d,
                               d * (1.0f + (c - 1.0f) * a)}[static_cast<size_t>(blend)];
                wrong_difference = std::max(wrong_difference, std::abs(d * c - d * (c * t + s)));
            }
            // Multiply に空気遠近を掛けた誤りを、見分けられる。
            CHECK(wrong_difference > 0.01f);
            CheckColor(drawn, expected, 0.005f);
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: soft particles")
{
    DeferredFixture fixture(400, 400);
    SetBlackBoard(fixture, 0.6f);
    SetParticle(fixture, {.use_soft_particles = true});
    RenderScene scene = MakeDarkScene();
    scene.lights.push_back(Sun(FRONT));
    AddCube(scene, BOARD_GUID, {0.0f, 0.0f, 10.25f}, 20.0f);
    const Rgb behind = ReadPixel(fixture.Render(scene));
    AddParticle(scene);
    CheckGray(ReadPixel(fixture.Render(scene)), 1.01f * 0.25f + behind[0] * 0.75f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleLit: unlit does not change")
{
    DeferredFixture fixture(400, 400);
    SetParticle(fixture, {}, UNLIT_SHADER);
    RenderScene scene = MakeDarkScene();
    AddParticle(scene);
    const DeferredFrame dark = fixture.Render(scene);
    CheckGray(ReadPixel(dark), 1.0f, 0.001f);
    scene.lights = {Sun(FRONT), Point()};
    CHECK(fixture.Render(scene).scene_color.values == dark.scene_color.values);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// 時間に合否は付けない。Release で、このテストだけを実行した値を見る。
TEST_CASE("ParticleLit: ten thousand particles")
{
    constexpr int WARMUP_COUNT = IS_DEBUG ? 1 : 20;
    constexpr int FRAME_COUNT = IS_DEBUG ? 1 : 60;
    DeferredFixture fixture(1920, 1080, false);
    RenderScene scene = MakeDarkScene();
    scene.lights.push_back(Sun(FRONT));
    std::vector<ParticleDrawData> particles;
    for (int y = 0; y < 80; ++y)
    {
        for (int x = 0; x < 125; ++x)
        {
            particles.push_back(
                MakeParticle({-9.92f + 0.16f * static_cast<float>(x), -5.53f + 0.14f * static_cast<float>(y), 0.0f},
                             0.2f, 0.2f, WHITE));
        }
    }
    Tests::AddBatch(scene, particles, SOLID_GUID);
    for (const char* shader : {UNLIT_SHADER, LIT_SHADER})
    {
        SetParticle(fixture, {}, shader);
        for (int frame = 0; frame < WARMUP_COUNT; ++frame)
        {
            REQUIRE(ReadPixel(fixture.Render(scene), 960, 540)[0] > 0.9f);
        }
        double total = 0.0;
        double largest = 0.0;
        for (int frame = 0; frame < FRAME_COUNT; ++frame)
        {
            REQUIRE(ReadPixel(fixture.Render(scene), 960, 540)[0] > 0.9f);
            const double milliseconds = fixture.ReadPassMilliseconds("Transparent");
            total += milliseconds;
            largest = std::max(largest, milliseconds);
        }
        MESSAGE(std::string(shader == UNLIT_SHADER ? "Unlit" : "Lit"), ": average ", total / FRAME_COUNT, " ms, max ",
                largest, " ms");
    }
}

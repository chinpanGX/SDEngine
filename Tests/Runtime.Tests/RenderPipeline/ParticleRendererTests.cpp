#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/TextureImage.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "Runtime/ParticleExtract.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/Particles/ParticleControl.h"
#include "Scene/Particles/ParticleSystemRenderer.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::DeferredFrame;
    using SDEngine::Tests::FloatImage;
    using SDEngine::Tests::MaterialFileRef;

    constexpr const char* SOLID_GUID = "7b0200000000000000000000000002a5";
    constexpr const char* QUADRANTS_GUID = "7b0200000000000000000000000002a6";
    constexpr Color RED = {1.0f, 0.0f, 0.0f, 1.0f};
    constexpr Color GREEN = {0.0f, 1.0f, 0.0f, 1.0f};
    constexpr Color WHITE = {1.0f, 1.0f, 1.0f, 1.0f};
    // カメラ (0, 0, -10)、画角 60 度で、原点の面の高さの半分。
    const float HALF_HEIGHT = 10.0f * std::tan(0.5235988f);

    // カメラは (0, 0, -10) から +Z を向く。画角は 60 度。
    RenderScene MakeScene()
    {
        RenderScene scene;
        RenderCamera camera;
        camera.camera.position = {0.0f, 0.0f, -10.0f};
        scene.camera = camera;
        return scene;
    }

    ParticleDrawData MakeParticle(const Vector3& position, float width, float height, const Color& color = RED)
    {
        ParticleDrawData particle;
        particle.position = position;
        particle.width = width;
        particle.height = height;
        particle.color = color;
        return particle;
    }

    void AddBatch(RenderScene& scene, std::span<const ParticleDrawData> particles, const char* material,
                  float minimum = 0.0f, float maximum = 1.0f, ParticleSortMode sort = ParticleSortMode::None)
    {
        ParticleBatch batch;
        batch.first_particle = static_cast<uint32_t>(scene.particles.size());
        batch.particle_count = static_cast<uint32_t>(particles.size());
        batch.material = MaterialFileRef(material);
        batch.sort_mode = sort;
        batch.min_screen_size = minimum;
        batch.max_screen_size = maximum;
        scene.particles.insert(scene.particles.end(), particles.begin(), particles.end());
        scene.particle_batches.push_back(batch);
    }

    struct Box
    {
        int left = 100000;
        int top = 100000;
        int right = -1;
        int bottom = -1;
        [[nodiscard]] int Width() const
        {
            return this->right - this->left + 1;
        }
        [[nodiscard]] int Height() const
        {
            return this->bottom - this->top + 1;
        }
    };

    // channel の値が 0.5 より大きい画素を囲む箱。
    Box Measure(const FloatImage& image, uint32_t channel = 0)
    {
        Box box;
        for (uint32_t y = 0; y < image.height; ++y)
        {
            for (uint32_t x = 0; x < image.width; ++x)
            {
                if (image.At(x, y, channel) > 0.5f)
                {
                    box.left = std::min(box.left, static_cast<int>(x));
                    box.right = std::max(box.right, static_cast<int>(x));
                    box.top = std::min(box.top, static_cast<int>(y));
                    box.bottom = std::max(box.bottom, static_cast<int>(y));
                }
            }
        }
        return box;
    }

    // 粒 1 つを描いた箱。
    Box DrawOne(DeferredFixture& fixture, float width, float height, float minimum, float maximum)
    {
        RenderScene scene = MakeScene();
        const ParticleDrawData particle = MakeParticle({0, 0, 0}, width, height);
        AddBatch(scene, {&particle, 1}, SOLID_GUID, minimum, maximum);
        const DeferredFrame frame = fixture.Render(scene);
        CHECK(fixture.GetDebugMessageCount() == 0);
        return Measure(frame.scene_color);
    }

    // 0 が赤、1 が緑、2 が青、3 が白、-1 がほか。
    int Classify(const FloatImage& image, uint32_t x, uint32_t y)
    {
        const bool r = image.At(x, y, 0) > 0.5f;
        const bool g = image.At(x, y, 1) > 0.5f;
        const bool b = image.At(x, y, 2) > 0.5f;
        return r && g && b ? 3 : r && !g && !b ? 0 : !r && g && !b ? 1 : !r && !g && b ? 2 : -1;
    }

    // 幅と高さが 2 の四角の、左上、右上、左下、右下の色。
    std::array<int, 4> DrawQuadrants(DeferredFixture& fixture, float width, float height, float rotation)
    {
        RenderScene scene = MakeScene();
        ParticleDrawData particle = MakeParticle({0, 0, 0}, width, height, WHITE);
        particle.rotation = rotation;
        AddBatch(scene, {&particle, 1}, QUADRANTS_GUID, 0.0f, 0.5f);
        const DeferredFrame frame = fixture.Render(scene);
        CHECK(fixture.GetDebugMessageCount() == 0);
        const FloatImage& image = frame.scene_color;
        return {Classify(image, 183, 183), Classify(image, 217, 183), Classify(image, 183, 217),
                Classify(image, 217, 217)};
    }

    // 画面の 1 画素の、原点の面での長さ（画面は 400×400）。
    const float PIXEL = 2.0f * HALF_HEIGHT / 400.0f;

    // QUADRANTS_GUID の材質の絵を、分けて描く。四角は正方形。
    FloatImage DrawSheet(DeferredFixture& fixture, const Vector3& position, float size, uint32_t columns, uint32_t rows,
                         int sheet_frame)
    {
        RenderScene scene = MakeScene();
        ParticleDrawData particle = MakeParticle(position, size, size, WHITE);
        particle.frame = static_cast<float>(sheet_frame);
        AddBatch(scene, {&particle, 1}, QUADRANTS_GUID);
        scene.particle_batches.back().sheet_columns = columns;
        scene.particle_batches.back().sheet_rows = rows;
        DeferredFrame frame = fixture.Render(scene);
        CHECK(fixture.GetDebugMessageCount() == 0);
        return std::move(frame.scene_color);
    }

    std::array<int, 4> ClassifyCorners(const FloatImage& image)
    {
        return {Classify(image, 183, 183), Classify(image, 217, 183), Classify(image, 183, 217),
                Classify(image, 217, 217)};
    }

    // 材質の絵を、ミップ付きの 4 色の絵に替える。ファイルの絵はミップが 1 段なので、粗いミップでの混ざりを
    // 確かめられないため。64×64 で 7 段。最後の段（1×1）は 4 色の平均。最初に描く前に呼ぶ。
    void UseMippedQuadrants(DeferredFixture& fixture)
    {
        fixture.on_frame_begin = [&fixture, is_done = false]() mutable {
            if (is_done)
            {
                return;
            }
            is_done = true;
            static constexpr std::array<std::array<uint8_t, 3>, 4> COLORS = {
                {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}}};
            Asset::TextureImage image{.format = Asset::TextureFormat::Rgba8UnormSrgb, .width = 64, .height = 64};
            for (uint32_t size = 64; size >= 1; size /= 2)
            {
                Asset::TextureMip mip{size, size, std::vector<uint8_t>(static_cast<size_t>(size) * size * 4, 255)};
                for (uint32_t y = 0; y < size; ++y)
                {
                    for (uint32_t x = 0; x < size; ++x)
                    {
                        const uint32_t cell = (y >= size / 2 ? 2u : 0u) + (x >= size / 2 ? 1u : 0u);
                        for (uint32_t channel = 0; channel < 3; ++channel)
                        {
                            mip.pixels[(static_cast<size_t>(y) * size + x) * 4 + channel] =
                                size == 1 ? uint8_t{188} : COLORS[cell][channel];
                        }
                    }
                }
                image.mips.push_back(std::move(mip));
            }
            auto uploaded = fixture.GetTextureUploader().Upload(image);
            REQUIRE(uploaded.has_value());
            fixture.GetMaterialCache().AddTexture(
                AssetRef{.guid = *Guid::Parse("7b0200000000000000000000000002a7"), .file_id = 2800000}, true,
                UploadedTexture{.texture = std::move(*uploaded),
                                .info = {true, image.width, image.height, static_cast<uint32_t>(image.mips.size())}});
        };
    }

    // 粒の無い絵。空の色は画素ごとに違うので、描かれた画素を見分けるために比べる。
    FloatImage DrawBackground(DeferredFixture& fixture)
    {
        DeferredFrame frame = fixture.Render(MakeScene());
        return std::move(frame.scene_color);
    }

    // 描かれた画素（background と違う画素）の数。channel（0 が赤、1 が緑、2 が青）が 0.5 以下か、ほかの色が 0.02 を
    // 超える画素があれば -1。
    int CountPurePixels(const FloatImage& image, const FloatImage& background, uint32_t channel)
    {
        int count = 0;
        for (uint32_t y = 0; y < image.height; ++y)
        {
            for (uint32_t x = 0; x < image.width; ++x)
            {
                bool is_drawn = false;
                for (uint32_t index = 0; index < 3; ++index)
                {
                    is_drawn = is_drawn || std::abs(image.At(x, y, index) - background.At(x, y, index)) > 0.02f;
                }
                if (!is_drawn)
                {
                    continue;
                }
                const float other = std::max(image.At(x, y, (channel + 1) % 3), image.At(x, y, (channel + 2) % 3));
                if (image.At(x, y, channel) <= 0.5f || other > 0.02f)
                {
                    return -1;
                }
                ++count;
            }
        }
        return count;
    }

    // スクリプトが書いた粒を 1 フレーム進め、寿命が 0 の粒を足して、描く一覧にする。
    // 進めるのは、速度が有限でない粒の位置を、有限でない値にするため。
    RenderScene ExtractWritten(std::vector<Scene::Particle> particles, Scene::ParticleSortMode sort_mode)
    {
        Tests::ParticleFixture fixture;
        Scene::ParticleSystem system = Tests::MakeSystem();
        system.rate_over_time = Tests::MakeConstant(0.0f);
        Scene::Entity entity = fixture.Add(1, system);
        entity.Add(Scene::ParticleSystemRenderer{.material = MaterialFileRef(SOLID_GUID), .sort_mode = sort_mode});
        Scene::ParticleControl control(fixture.scene, entity);
        control.SetParticles(particles);
        fixture.Run();
        particles.resize(control.GetParticleCount());
        REQUIRE(control.GetParticles(particles) == particles.size());
        Scene::Particle ending = Tests::MakeValidParticle();
        ending.lifetime = 0.0f;
        particles.push_back(ending);
        control.SetParticles(particles);
        RenderScene scene = MakeScene();
        ExtractParticles(fixture.scene, scene);
        return scene;
    }
}

TEST_CASE("ParticleRenderer: the quad has a width and a height")
{
    DeferredFixture fixture(400, 400);
    const Box box = DrawOne(fixture, 2.0f, 3.0f, 0.0f, 1.0f);
    const float pixels = 200.0f / HALF_HEIGHT;
    CHECK(std::abs(static_cast<float>(box.Width()) - 2.0f * pixels) <= 2.0f);
    CHECK(std::abs(static_cast<float>(box.Height()) - 3.0f * pixels) <= 2.0f);
    CHECK(std::abs(box.left + box.right - 399) <= 2);
    CHECK(std::abs(box.top + box.bottom - 399) <= 2);
}

TEST_CASE("ParticleRenderer: the picture faces up")
{
    DeferredFixture fixture(400, 400);
    CHECK(DrawQuadrants(fixture, 2.0f, 2.0f, 0.0f) == std::array<int, 4>{0, 1, 2, 3});
    CHECK(DrawQuadrants(fixture, -2.0f, 2.0f, 0.0f) == std::array<int, 4>{1, 0, 3, 2});
    CHECK(DrawQuadrants(fixture, 2.0f, -2.0f, 0.0f) == std::array<int, 4>{2, 3, 0, 1});
}

TEST_CASE("ParticleRenderer: the picture turns")
{
    DeferredFixture fixture(400, 400);
    // 時計回りに 90 度。
    CHECK(DrawQuadrants(fixture, 2.0f, 2.0f, 1.5707964f) == std::array<int, 4>{2, 0, 3, 1});
}

TEST_CASE("ParticleRenderer: a particle at the edge is drawn")
{
    DeferredFixture fixture(400, 400);
    RenderScene scene = MakeScene();
    const ParticleDrawData particle = MakeParticle({7, 0, 0}, 4.0f, 4.0f);
    AddBatch(scene, {&particle, 1}, SOLID_GUID);
    const DeferredFrame frame = fixture.Render(scene);
    CHECK(frame.scene_color.At(390, 200, 0) > 0.5f);
    CHECK(frame.scene_color.At(300, 200, 0) < 0.5f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: the screen size is limited")
{
    // 割合は、画面の幅で決める。
    {
        DeferredFixture fixture(400, 200);
        CHECK(std::abs(DrawOne(fixture, 100.0f, 100.0f, 0.0f, 0.5f).Width() - 200) <= 2);
        const Box far_box = DrawOne(fixture, 0.01f, 0.01f, 0.1f, 1.0f);
        CHECK(std::abs(far_box.Width() - 40) <= 2);
        CHECK(std::abs(far_box.Height() - 40) <= 2);
    }
    {
        DeferredFixture fixture(200, 400);
        const Box near_box = DrawOne(fixture, 100.0f, 100.0f, 0.0f, 0.5f);
        CHECK(std::abs(near_box.Width() - 100) <= 2);
        CHECK(std::abs(near_box.Height() - 100) <= 2);
        const Box far_box = DrawOne(fixture, 0.01f, 0.01f, 0.1f, 1.0f);
        CHECK(std::abs(far_box.Width() - 20) <= 2);
        CHECK(std::abs(far_box.Height() - 20) <= 2);
    }
}

TEST_CASE("ParticleRenderer: minimum larger than maximum")
{
    DeferredFixture fixture(400, 400);
    for (const float size : {2.0f * HALF_HEIGHT, 0.02f * HALF_HEIGHT})
    {
        const Box box = DrawOne(fixture, size, size, 0.5f, 0.1f);
        CHECK(std::abs(box.Width() - 40) <= 2);
        CHECK(std::abs(box.Height() - 40) <= 2);
    }
}

TEST_CASE("ParticleRenderer: the width decides the limit")
{
    DeferredFixture fixture(400, 400);
    const float pixel = HALF_HEIGHT / 200.0f;
    Box box = DrawOne(fixture, 200.0f, 100.0f, 0.0f, 0.5f);
    CHECK(std::abs(box.Width() - 200) <= 2);
    CHECK(std::abs(box.Height() - 100) <= 2);
    box = DrawOne(fixture, 100.0f, 200.0f, 0.0f, 0.5f);
    CHECK(std::abs(box.Width() - 200) <= 2);
    CHECK(box.Height() == 400);
    // 高さだけが範囲を外れても、縮めない。
    box = DrawOne(fixture, 100.0f * pixel, 300.0f * pixel, 0.0f, 0.5f);
    CHECK(std::abs(box.Width() - 100) <= 2);
    CHECK(std::abs(box.Height() - 300) <= 2);
    box = DrawOne(fixture, 0.02f, 0.01f, 0.1f, 1.0f);
    CHECK(std::abs(box.Width() - 40) <= 2);
    CHECK(std::abs(box.Height() - 20) <= 2);
    box = DrawOne(fixture, 0.01f, 0.03f, 0.1f, 1.0f);
    CHECK(std::abs(box.Width() - 40) <= 2);
    CHECK(std::abs(box.Height() - 120) <= 2);
}

TEST_CASE("ParticleRenderer: a negative width is limited")
{
    DeferredFixture fixture(400, 400);
    Box box = DrawOne(fixture, -100.0f, 100.0f, 0.0f, 0.5f);
    CHECK(std::abs(box.Width() - 200) <= 2);
    CHECK(std::abs(box.Height() - 200) <= 2);
    box = DrawOne(fixture, -0.01f, 0.01f, 0.1f, 1.0f);
    CHECK(std::abs(box.Width() - 40) <= 2);
    CHECK(std::abs(box.Height() - 40) <= 2);
}

TEST_CASE("ParticleRenderer: two views in one frame")
{
    DeferredFixture fixture(400, 200);
    RenderScene scene = MakeScene();
    const std::array<ParticleDrawData, 2> particles = {MakeParticle({0, 0, -1}, 100.0f, 100.0f, RED),
                                                       MakeParticle({0, 0, 1}, 100.0f, 100.0f, GREEN)};
    AddBatch(scene, particles, SOLID_GUID, 0.0f, 0.5f, ParticleSortMode::ByDistance);
    std::array<Tests::FixtureView, 2> views;
    views[0] = {.camera = scene.camera->camera, .width = 400, .height = 200};
    views[1] = {.camera = scene.camera->camera, .width = 200, .height = 400};
    views[1].camera.position = {0.0f, 0.0f, 10.0f};
    // Y で 180 度（-Z を向く）。
    views[1].camera.rotation = {0.0f, 1.0f, 0.0f, 0.0f};
    const std::vector<DeferredFrame> frames = fixture.RenderViews(scene, views);
    REQUIRE(frames.size() == 2);
    // 近い粒が手前。ビューごとに並べる。
    CHECK(frames[0].scene_color.At(200, 100, 0) > 0.5f);
    CHECK(frames[0].scene_color.At(200, 100, 1) < 0.5f);
    CHECK(frames[1].scene_color.At(100, 200, 1) > 0.5f);
    CHECK(frames[1].scene_color.At(100, 200, 0) < 0.5f);
    // 割合は、それぞれの画面の幅で決める。
    CHECK(std::abs(Measure(frames[0].scene_color, 0).Width() - 200) <= 2);
    CHECK(std::abs(Measure(frames[1].scene_color, 1).Width() - 100) <= 2);
    // 部品 1 つは、ビューごとに 1 回の描画。
    CHECK(fixture.GetDrawCount() >= 2);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: the particle limit")
{
    DeferredFixture fixture(400, 400);
    RenderScene scene = MakeScene();
    const std::vector<ParticleDrawData> stacked(65530, MakeParticle({-5.0f, 0.0f, 0.0f}, 0.5f, 0.5f));
    AddBatch(scene, stacked, SOLID_GUID);
    std::vector<ParticleDrawData> row;
    for (int index = 0; index < 10; ++index)
    {
        row.push_back(MakeParticle({-3.0f + 0.8f * static_cast<float>(index), 0.0f, 0.0f}, 0.4f, 0.4f, GREEN));
    }
    AddBatch(scene, row, SOLID_GUID);
    const Tests::ParticleWarningCounter warnings;
    const float pixels = 200.0f / HALF_HEIGHT;
    for (int round = 0; round < 2; ++round)
    {
        const DeferredFrame frame = fixture.Render(scene);
        // 上限までの 6 つだけを描く。
        for (int index = 0; index < 10; ++index)
        {
            const uint32_t x = static_cast<uint32_t>(200.0f + (-3.0f + 0.8f * static_cast<float>(index)) * pixels);
            CAPTURE(index);
            CHECK((frame.scene_color.At(x, 200, 1) > 0.5f) == (index < 6));
        }
    }
    CHECK(warnings.count == 1);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: bright colors and exposure")
{
    DeferredFixture fixture(400, 400);
    const Guid solid = *Guid::Parse(SOLID_GUID);
    for (const float emission : {0.0f, 3.0f})
    {
        REQUIRE(
            fixture.particle_materials->PatchDocument(Asset::AssetGuid(solid), "m_SavedProperties.m_Floats._Blend", 0));
        REQUIRE(fixture.particle_materials->PatchDocument(Asset::AssetGuid(solid),
                                                          "m_SavedProperties.m_Colors._EmissionColor",
                                                          nlohmann::json::array({emission, emission, emission, 1.0f})));
        // EV100 で 0 と 14。色 1 は、カメラの露出によらず 1。
        for (const float shutter : {1.0f, 1.0f / 16384.0f})
        {
            RenderScene scene = MakeScene();
            scene.camera->aperture = 1.0f;
            scene.camera->shutter_speed = shutter;
            scene.camera->iso = 100.0f;
            const ParticleDrawData particle = MakeParticle({0, 0, 0}, 2.0f, 2.0f, WHITE);
            AddBatch(scene, {&particle, 1}, SOLID_GUID);
            const DeferredFrame frame = fixture.Render(scene);
            CAPTURE(emission);
            CAPTURE(shutter);
            for (uint32_t channel = 0; channel < 3; ++channel)
            {
                CHECK(std::abs(frame.scene_color.At(200, 200, channel) - (1.0f + emission)) <= 1.0f / 255.0f);
            }
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

namespace
{
    constexpr const char* GRAY_GUID = "7b02000000000000000000000000000a";
    constexpr const char* GLASS_GUID = "7b0200000000000000000000000000a2";

    // 内蔵の Cube を置く。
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

    uint32_t CountPass(const DeferredFixture& fixture, std::string_view name)
    {
        const std::vector<std::string>& names = fixture.GetExecutedPassNames();
        return static_cast<uint32_t>(std::ranges::count(names, name));
    }
}

TEST_CASE("ParticleRenderer: occlusion and depth")
{
    uint32_t transparent_passes = 0;
    // 深度を読んだあとの土台は、続けて描けない（深度が、コピー元の状態で残る）。そのため、1 回ごとに作る。
    const auto render = [&transparent_passes](const RenderScene& scene) {
        DeferredFixture fixture(400, 400);
        fixture.ProbeDepth(200, 200);
        fixture.ProbeDepth(140, 200);
        fixture.ProbeDepth(10, 10);
        DeferredFrame frame = fixture.Render(scene);
        transparent_passes = CountPass(fixture, "Transparent");
        CHECK(fixture.GetDebugMessageCount() == 0);
        return frame;
    };
    RenderScene plain = MakeScene();
    AddCube(plain, GRAY_GUID, {0.0f, 0.0f, 0.0f}, 2.0f);
    const DeferredFrame without = render(plain);

    // 不透明の物の奥の粒は、描かれない。
    RenderScene behind = plain;
    const ParticleDrawData far_particle = MakeParticle({0, 0, 5}, 1.5f, 1.5f);
    AddBatch(behind, {&far_particle, 1}, SOLID_GUID);
    const DeferredFrame hidden = render(behind);
    CHECK(transparent_passes == 1);
    for (uint32_t channel = 0; channel < 3; ++channel)
    {
        CHECK(hidden.scene_color.At(200, 200, channel) == without.scene_color.At(200, 200, channel));
    }

    // 手前の粒は描かれ、深度は変えない。
    RenderScene front = plain;
    const ParticleDrawData near_particle = MakeParticle({0, 0, -5}, 3.0f, 3.0f);
    AddBatch(front, {&near_particle, 1}, SOLID_GUID);
    const DeferredFrame visible = render(front);
    CHECK(visible.scene_color.At(200, 200, 0) > 0.5f);
    CHECK(visible.scene_color.At(140, 200, 0) > 0.5f);
    REQUIRE(without.depth.size() == 3);
    CHECK(hidden.depth == without.depth);
    CHECK(visible.depth == without.depth);
}

TEST_CASE("ParticleRenderer: one draw for one particle system")
{
    DeferredFixture fixture(400, 400);
    RenderScene scene = MakeScene();
    AddCube(scene, GLASS_GUID, {0.0f, 0.0f, 0.0f}, 2.0f);
    (void)fixture.Render(scene);
    const uint32_t board_only = fixture.GetDrawCount();
    std::vector<ParticleDrawData> particles;
    for (int index = 0; index < 5; ++index)
    {
        particles.push_back(MakeParticle({-2.0f + static_cast<float>(index), 0.0f, -3.0f}, 0.5f, 0.5f));
    }
    AddBatch(scene, particles, SOLID_GUID);
    for (ParticleDrawData& particle : particles)
    {
        particle.position.z = 3.0f;
    }
    AddBatch(scene, particles, SOLID_GUID);
    (void)fixture.Render(scene);
    CHECK(fixture.GetDrawCount() == board_only + 2);
    CHECK(CountPass(fixture, "Transparent") == 1);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: no particles, no change")
{
    RenderScene opaque = MakeScene();
    AddCube(opaque, GRAY_GUID, {0.0f, 0.0f, 0.0f}, 2.0f);
    RenderScene with_glass = opaque;
    AddCube(with_glass, GLASS_GUID, {0.0f, 0.0f, -4.0f}, 1.0f);
    DeferredFixture with_cache(400, 400);
    DeferredFixture without_cache(400, 400);
    without_cache.use_particle_materials = false;
    for (const bool has_glass : {false, true})
    {
        CAPTURE(has_glass);
        const RenderScene& scene = has_glass ? with_glass : opaque;
        const DeferredFrame a = with_cache.Render(scene);
        const DeferredFrame b = without_cache.Render(scene);
        CHECK(a.scene_color.values == b.scene_color.values);
        CHECK(a.output.values == b.output.values);
        CHECK(with_cache.GetExecutedPassNames() == without_cache.GetExecutedPassNames());
        CHECK(CountPass(with_cache, "Transparent") == (has_glass ? 1u : 0u));
        CHECK(CountPass(without_cache, "Transparent") == (has_glass ? 1u : 0u));
    }
    CHECK(with_cache.GetDebugMessageCount() == 0);
    CHECK(without_cache.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: a view without materials draws no particles")
{
    DeferredFixture fixture(400, 400);
    fixture.use_particle_materials = false;
    RenderScene scene = MakeScene();
    const ParticleDrawData particle = MakeParticle({0, 0, 0}, 2.0f, 2.0f);
    AddBatch(scene, {&particle, 1}, SOLID_GUID);
    const DeferredFrame frame = fixture.Render(scene);
    CHECK(frame.scene_color.At(200, 200, 0) < 0.5f);
    CHECK(CountPass(fixture, "Transparent") == 0);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ParticleRenderer: a sheet shows one cell")
{
    DeferredFixture fixture(400, 400);
    for (int sheet_frame = 0; sheet_frame < 4; ++sheet_frame)
    {
        CAPTURE(sheet_frame);
        const FloatImage image = DrawSheet(fixture, {0, 0, 0}, 2.0f, 2, 2, sheet_frame);
        CHECK(ClassifyCorners(image) == std::array<int, 4>{sheet_frame, sheet_frame, sheet_frame, sheet_frame});
    }
}

TEST_CASE("ParticleRenderer: a sheet with different columns and rows")
{
    DeferredFixture fixture(400, 400);
    // 左上、右上、左下、右下。0 が赤、1 が緑、2 が青、3 が白。
    CHECK(ClassifyCorners(DrawSheet(fixture, {0, 0, 0}, 2.0f, 2, 1, 0)) == std::array<int, 4>{0, 0, 2, 2});
    CHECK(ClassifyCorners(DrawSheet(fixture, {0, 0, 0}, 2.0f, 2, 1, 1)) == std::array<int, 4>{1, 1, 3, 3});
    CHECK(ClassifyCorners(DrawSheet(fixture, {0, 0, 0}, 2.0f, 1, 2, 0)) == std::array<int, 4>{0, 1, 0, 1});
    CHECK(ClassifyCorners(DrawSheet(fixture, {0, 0, 0}, 2.0f, 1, 2, 1)) == std::array<int, 4>{2, 3, 2, 3});
}

TEST_CASE("ParticleRenderer: no color from the next cell")
{
    DeferredFixture fixture(400, 400);
    UseMippedQuadrants(fixture);
    const FloatImage background = DrawBackground(fixture);
    for (uint32_t sheet_frame = 0; sheet_frame < 3; ++sheet_frame)
    {
        CAPTURE(sheet_frame);
        // 絵より大きい四角、ミップの間を読む四角、画面で 2 画素の四角。
        for (const float size : {2.0f, 0.6f, 2.0f * PIXEL})
        {
            CAPTURE(size);
            const FloatImage image = DrawSheet(fixture, {0, 0, 0}, size, 2, 2, static_cast<int>(sheet_frame));
            CHECK(CountPurePixels(image, background, sheet_frame) > 0);
        }
    }
}

TEST_CASE("ParticleRenderer: a tiny cell keeps its color")
{
    DeferredFixture fixture(400, 400);
    UseMippedQuadrants(fixture);
    const FloatImage background = DrawBackground(fixture);
    // 画素 (200, 199) の中心。
    const Vector3 center = {0.5f * PIXEL, 0.5f * PIXEL, 0.0f};
    struct Case
    {
        uint32_t columns;
        int sheet_frame;
        uint32_t channel;
    };
    for (const Case& item : {Case{2, 0, 0}, Case{2, 1, 1}, Case{2, 2, 2}, Case{3, 0, 0}})
    {
        CAPTURE(item.columns);
        CAPTURE(item.sheet_frame);
        const FloatImage image = DrawSheet(fixture, center, 0.5f * PIXEL, item.columns, 2, item.sheet_frame);
        CHECK(image.At(200, 199, item.channel) > 0.5f);
        CHECK(CountPurePixels(image, background, item.channel) == 1);
    }
}

TEST_CASE("ParticleRenderer: invalid particles from a script")
{
    Scene::Particle origin = Tests::MakeValidParticle();
    origin.position = {0.0f, 0.0f, 0.0f};
    origin.start_size = 2.0f;
    std::vector<Scene::Particle> invalid = {origin};
    for (const Tests::InvalidParticleCase& item : Tests::MakeInvalidParticleCases())
    {
        invalid.push_back(item.particle);
    }
    // 有限でない粒を入れた側で、描かれる粒だけ。
    Scene::Particle endless = Tests::MakeValidParticle();
    endless.lifetime = std::numeric_limits<float>::infinity();
    Scene::Particle ageless = endless;
    ageless.age = std::numeric_limits<float>::quiet_NaN();
    const std::vector<Scene::Particle> finite = {origin, endless, ageless};

    DeferredFixture fixture(400, 400);
    for (const Scene::ParticleSortMode sort_mode :
         {Scene::ParticleSortMode::None, Scene::ParticleSortMode::ByDistance, Scene::ParticleSortMode::OldestInFront,
          Scene::ParticleSortMode::YoungestInFront})
    {
        CAPTURE(static_cast<int>(sort_mode));
        RenderScene invalid_scene = ExtractWritten(invalid, sort_mode);
        RenderScene finite_scene = ExtractWritten(finite, sort_mode);
        REQUIRE(invalid_scene.particles.size() == 4);
        REQUIRE(finite_scene.particles.size() == 4);
        const DeferredFrame invalid_frame = fixture.Render(invalid_scene);
        const DeferredFrame finite_frame = fixture.Render(finite_scene);
        CHECK(finite_frame.scene_color.At(200, 200, 0) > 0.5f);
        CHECK(invalid_frame.scene_color.values == finite_frame.scene_color.values);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

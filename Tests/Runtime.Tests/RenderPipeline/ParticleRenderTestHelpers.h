#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeProfile.h"

// 粒を描いて、画素を調べるテストの準備。
namespace SDEngine::Tests
{
    inline constexpr const char* SOLID_GUID = "7b0200000000000000000000000002a5";
    inline constexpr const char* QUADRANTS_GUID = "7b0200000000000000000000000002a6";
    // 不透明の灰色、半透明、Emission だけで色を決める板の材質。
    inline constexpr const char* GRAY_GUID = "7b02000000000000000000000000000a";
    inline constexpr const char* GLASS_GUID = "7b0200000000000000000000000000a2";
    inline constexpr const char* BOARD_GUID = "7b02000000000000000000000000000c";
    inline constexpr Color RED = {1.0f, 0.0f, 0.0f, 1.0f};
    inline constexpr Color GREEN = {0.0f, 1.0f, 0.0f, 1.0f};
    inline constexpr Color WHITE = {1.0f, 1.0f, 1.0f, 1.0f};
    // カメラ (0, 0, -10)、画角 60 度で、原点の面の高さの半分。
    inline const float HALF_HEIGHT = 10.0f * std::tan(0.5235988f);

    // カメラは (0, 0, -10) から +Z を向く。画角は 60 度。
    inline RenderPipeline::RenderScene MakeScene()
    {
        RenderPipeline::RenderScene scene;
        RenderPipeline::RenderCamera camera;
        camera.camera.position = {0.0f, 0.0f, -10.0f};
        scene.camera = camera;
        return scene;
    }

    inline RenderPipeline::ParticleDrawData MakeParticle(const Vector3& position, float width, float height,
                                                         const Color& color = RED)
    {
        RenderPipeline::ParticleDrawData particle;
        particle.position = position;
        particle.width = width;
        particle.height = height;
        particle.color = color;
        return particle;
    }

    inline void AddBatch(RenderPipeline::RenderScene& scene,
                         std::span<const RenderPipeline::ParticleDrawData> particles, const char* material,
                         float minimum = 0.0f, float maximum = 1.0f,
                         RenderPipeline::ParticleSortMode sort = RenderPipeline::ParticleSortMode::None)
    {
        RenderPipeline::ParticleBatch batch;
        batch.first_particle = static_cast<uint32_t>(scene.particles.size());
        batch.particle_count = static_cast<uint32_t>(particles.size());
        batch.material = MaterialFileRef(material);
        batch.sort_mode = sort;
        batch.min_screen_size = minimum;
        batch.max_screen_size = maximum;
        scene.particles.insert(scene.particles.end(), particles.begin(), particles.end());
        scene.particle_batches.push_back(batch);
    }

    // 粒 1 つの部品を足す。部品の中心は、粒の位置。ほかの半透明との前後が、部品の中心で決まるため。
    inline void AddParticle(RenderPipeline::RenderScene& scene, const RenderPipeline::ParticleDrawData& particle,
                            const char* material = SOLID_GUID, float max_screen_size = 1.0f)
    {
        AddBatch(scene, std::span(&particle, 1), material, 0.0f, max_screen_size);
        scene.particle_batches.back().center = particle.position;
    }

    inline void AddParticle(RenderPipeline::RenderScene& scene, const Vector3& position = {0.0f, 0.0f, 0.0f},
                            float size = 4.0f, const Color& color = WHITE, const char* material = SOLID_GUID,
                            float max_screen_size = 1.0f)
    {
        AddParticle(scene, MakeParticle(position, size, size, color), material, max_screen_size);
    }

    // 内蔵の Cube を置く。
    inline void AddCube(RenderPipeline::RenderScene& scene, const RenderPipeline::RenderMaterialRef& material,
                        const Float3& position, float scale)
    {
        scene.materials.push_back(material);
        RenderPipeline::RenderMeshItem item;
        item.world = Multiply(MakeScaling({scale, scale, scale}), MakeTranslation(position));
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        item.material_first = static_cast<uint32_t>(scene.materials.size() - 1);
        item.material_count = 1;
        scene.meshes.push_back(item);
    }

    inline void AddCube(RenderPipeline::RenderScene& scene, const char* material, const Float3& position, float scale)
    {
        AddCube(scene, {.asset = MaterialFileRef(material)}, position, scale);
    }

    // SOLID_GUID の粒の材質の、重ね方（0〜3）と Emission（リニア）を決める。前の条件の値を残さない。
    inline void PatchParticle(DeferredFixture& fixture, int blend, float emission)
    {
        const Asset::AssetGuid guid(*Guid::Parse(SOLID_GUID));
        REQUIRE(fixture.particle_materials->PatchDocument(guid, "m_SavedProperties.m_Floats._Blend", blend));
        REQUIRE(fixture.particle_materials->PatchDocument(guid, "m_SavedProperties.m_Colors._EmissionColor",
                                                          nlohmann::json::array({emission, emission, emission, 1.0f})));
    }

    // BOARD_GUID の板を、光を受けず、Emission だけで色が決まるようにする。
    inline void PatchBoard(DeferredFixture& fixture, float emission)
    {
        const Asset::AssetGuid guid(*Guid::Parse(BOARD_GUID));
        REQUIRE(fixture.GetMaterials().PatchDocument(guid, "m_SavedProperties.m_Colors._BaseColor",
                                                     nlohmann::json::array({0.0f, 0.0f, 0.0f, 1.0f})));
        REQUIRE(fixture.GetMaterials().PatchDocument(guid, "m_SavedProperties.m_Colors._EmissionColor",
                                                     nlohmann::json::array({emission, emission, emission, 1.0f})));
    }

    // 板の Scene Color を target（リニア）にする。scene は、画面の中央に板が見えるシーン。
    // Emission と Scene Color の比（露出の係数）を、1 回描いて測る。
    inline void SetBoardSceneColor(DeferredFixture& fixture, const RenderPipeline::RenderScene& scene, float target)
    {
        constexpr float PROBE = 1000.0f;
        PatchBoard(fixture, PROBE);
        const float measured = fixture.Render(scene).scene_color.At(200, 200, 0);
        REQUIRE(measured > 0.0f);
        PatchBoard(fixture, PROBE * target / measured);
    }

    // 照明が掛けた露出の係数。
    inline float ReadExposure(DeferredFixture& fixture)
    {
        const std::vector<uint32_t> words = fixture.ReadExposureWords();
        REQUIRE(words.size() > 1);
        float value = 0.0f;
        std::memcpy(&value, &words[1], sizeof(value));
        return value;
    }

    inline RenderPipeline::VolumeInput MakeGlobalVolume(const RenderPipeline::VolumeProfile& profile)
    {
        RenderPipeline::VolumeInput input;
        input.mode = RenderPipeline::VolumeMode::Global;
        input.profile = &profile;
        input.weight = 1.0f;
        return input;
    }

    // カメラは原点で +Z を向く。昼の露出（EV100 で 14）。30 km 先に板を置く。
    inline RenderPipeline::RenderScene MakeAerialScene(const RenderPipeline::VolumeProfile& profile)
    {
        RenderPipeline::RenderScene scene;
        RenderPipeline::RenderCamera camera;
        camera.camera.far_plane = 50000.0f;
        camera.aperture = 1.0f;
        camera.shutter_speed = 1.0f / 16384.0f;
        camera.iso = 100.0f;
        scene.camera = camera;
        scene.volumes.push_back(MakeGlobalVolume(profile));
        // 太陽が無いと、散乱光が 0 になる。
        scene.sun = RenderPipeline::RenderSun{
            .to_light = {0.0f, 0.5f, -0.866f}, .color = {1.0f, 1.0f, 1.0f}, .intensity = 100000.0f};
        AddCube(scene, GRAY_GUID, {0.0f, 0.0f, 60000.0f}, 60000.0f);
        return scene;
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
    inline Box Measure(const FloatImage& image, uint32_t channel = 0)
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

    // 0 が赤、1 が緑、2 が青、3 が白、-1 がほか。
    inline int Classify(const FloatImage& image, uint32_t x, uint32_t y)
    {
        const bool r = image.At(x, y, 0) > 0.5f;
        const bool g = image.At(x, y, 1) > 0.5f;
        const bool b = image.At(x, y, 2) > 0.5f;
        return r && g && b ? 3 : r && !g && !b ? 0 : !r && g && !b ? 1 : !r && !g && b ? 2 : -1;
    }
}

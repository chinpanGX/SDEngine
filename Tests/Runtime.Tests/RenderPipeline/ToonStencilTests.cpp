#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"

#include "DeferredTestFixture.h"

// Toon の Stencil の印（FR-TOON-03）。Toon の画素は Depth Prepass で Stencil に 1 を書き、Deferred Lighting が
// その画素を飛ばす。BLEND は Depth Prepass に入らないので、印は 0 のまま。Scene Color は Toon Forward が
// 上書きするので、Stencil の面を直接読み戻して確かめる。

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::DeferredFixture;

    constexpr uint32_t TARGET_SIZE = 64;
    // Tests/Data/Material/Furnace/furnace_m0_s0.mat（白の Lit）の GUID と fileID。
    constexpr const char* LIT_MATERIAL_GUID = "6a0000000000000000000000000000e1";
    constexpr int64_t MATERIAL_FILE_ID = 2100000;

    RenderPipeline::RenderMeshItem MakeItem(float z, float scale, uint32_t material_index)
    {
        RenderPipeline::RenderMeshItem item;
        item.world = Multiply(MakeScaling({scale, scale, scale}), MakeTranslation({0.0f, 0.0f, z}));
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::SPHERE_MESH;
        item.material_first = material_index;
        item.material_count = 1;
        return item;
    }

    // 奥に巨大な Lit の球（前の面は z=10。画面いっぱい）、手前に小さい Toon の球。(32, 32) は Toon の球の上、(32, 8) は
    // Lit の球だけ。
    struct ProbeResult
    {
        std::vector<uint8_t> stencil;
        // Deferred Lighting 直後の Scene Color の R（Toon Forward を足さずに描いた値）。
        float toon_pixel_r = 0.0f;
        float lit_pixel_r = 0.0f;
    };

    ProbeResult RenderAndProbe(bool blend, bool skip_features)
    {
        DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
        fixture.skip_render_features = skip_features;
        RenderPipeline::MToonMaterialGpu toon;
        toon.blend = blend;
        const uint32_t toon_index = fixture.AddToonMaterial(toon);
        fixture.ProbeStencil(TARGET_SIZE / 2, TARGET_SIZE / 2);
        fixture.ProbeStencil(TARGET_SIZE / 2, 8);

        const auto guid = Guid::Parse(LIT_MATERIAL_GUID);
        REQUIRE(guid.has_value());
        RenderPipeline::RenderScene scene;
        // 白、L = 1 の一様な環境（空が物理的な大気になり、太陽が無いと環境光が 0 になるため。FR-RND-05）。
        scene.uniform_environment = Float3{1, 1, 1};
        scene.camera =
            RenderPipeline::RenderCamera{.camera = RenderPipeline::Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0})};
        scene.uniform_environment =
            Float3{1, 1, 1}; // 環境光が無いと Lit の画素が 0 になる（空が物理的な大気になったため）
        scene.materials.push_back({.asset = {.guid = *guid, .file_id = MATERIAL_FILE_ID}});
        scene.materials.push_back({.model = DeferredFixture::BUILTIN_MODEL, .material = toon_index, .mtoon = true});
        scene.meshes.push_back(MakeItem(40.0f, 60.0f, 0));
        scene.meshes.push_back(MakeItem(0.0f, 4.0f, 1));

        const Tests::DeferredFrame frame = fixture.Render(scene);
        CHECK(fixture.GetDebugMessageCount() == 0);
        ProbeResult result;
        result.stencil = frame.stencil;
        result.toon_pixel_r = frame.scene_color.At(TARGET_SIZE / 2, TARGET_SIZE / 2, 0);
        result.lit_pixel_r = frame.scene_color.At(TARGET_SIZE / 2, 8, 0);
        return result;
    }
}

TEST_CASE("toon pixels are marked in the stencil and skipped by deferred lighting") // FR-TOON-03
{
    const ProbeResult result = RenderAndProbe(false, false);
    const std::vector<uint8_t>& stencil = result.stencil;
    REQUIRE(stencil.size() == 2);
    CHECK(stencil[0] == 1);
    CHECK(stencil[1] == 0);
}

TEST_CASE("BLEND toon pixels are not marked in the stencil") // FR-TOON-03
{
    const ProbeResult result = RenderAndProbe(true, false);
    const std::vector<uint8_t>& stencil = result.stencil;
    REQUIRE(stencil.size() == 2);
    CHECK(stencil[0] == 0);
    CHECK(stencil[1] == 0);
}

TEST_CASE("deferred lighting leaves the toon pixel at the clear color and writes the lit pixel") // FR-TOON-03
{
    // Toon Forward を足さずに描く。Scene Color は Deferred Lighting の結果のまま。クリア色は (0, 0, 0, 0)。
    const ProbeResult result = RenderAndProbe(false, true);
    CHECK(result.toon_pixel_r == 0.0f);
    CHECK(result.lit_pixel_r > 0.0f);
}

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
    std::vector<uint8_t> RenderAndProbe(bool blend)
    {
        DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
        RenderPipeline::MToonMaterialGpu toon;
        toon.blend = blend;
        const uint32_t toon_index = fixture.AddToonMaterial(toon);
        fixture.ProbeStencil(TARGET_SIZE / 2, TARGET_SIZE / 2);
        fixture.ProbeStencil(TARGET_SIZE / 2, 8);

        const auto guid = Guid::Parse(LIT_MATERIAL_GUID);
        REQUIRE(guid.has_value());
        RenderPipeline::RenderScene scene;
        scene.camera =
            RenderPipeline::RenderCamera{.camera = RenderPipeline::Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0})};
        scene.materials.push_back({.asset = {.guid = *guid, .file_id = MATERIAL_FILE_ID}});
        scene.materials.push_back({.model = DeferredFixture::BUILTIN_MODEL, .material = toon_index, .mtoon = true});
        scene.meshes.push_back(MakeItem(40.0f, 60.0f, 0));
        scene.meshes.push_back(MakeItem(0.0f, 4.0f, 1));

        const Tests::DeferredFrame frame = fixture.Render(scene);
        CHECK(fixture.GetDebugMessageCount() == 0);
        return frame.stencil;
    }
}

TEST_CASE("toon pixels are marked in the stencil and skipped by deferred lighting") // FR-TOON-03
{
    const std::vector<uint8_t> stencil = RenderAndProbe(false);
    REQUIRE(stencil.size() == 2);
    CHECK(stencil[0] == 1);
    CHECK(stencil[1] == 0);
}

TEST_CASE("BLEND toon pixels are not marked in the stencil") // FR-TOON-03
{
    const std::vector<uint8_t> stencil = RenderAndProbe(true);
    REQUIRE(stencil.size() == 2);
    CHECK(stencil[0] == 0);
    CHECK(stencil[1] == 0);
}

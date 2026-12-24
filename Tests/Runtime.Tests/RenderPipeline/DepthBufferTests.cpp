#include <array>
#include <cmath>
#include <cstdint>

#include <doctest/doctest.h>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/RenderScene.h"

#include "DeferredTestFixture.h"

// 深度バッファの形式と Reverse-Z。以前は SimpleMeshRenderer の Lambert のテストにあった。
// 今は、Deferred 描画（GBuffer）のアルベドのデバッグ表示で確かめる。

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::DeferredFixture;
    namespace Rhi = RenderHardwareInterface;

    constexpr uint32_t TARGET_SIZE = 64;
    // Samples/Demo/Assets/VisualTests/Data/Material/DebugView/known_albedo.mat（線形のアルベド (0.0513, 0.2159, 0.5271)）と、
    // Samples/Demo/Assets/VisualTests/Data/Material/Furnace/furnace_m0_s0.mat（白）の GUID と fileID。
    constexpr const char* NEAR_MATERIAL_GUID = "6a0000000000000000000000000000d1";
    constexpr const char* FAR_MATERIAL_GUID = "6a0000000000000000000000000000e1";
    constexpr int64_t MATERIAL_FILE_ID = 2100000;
    constexpr float KNOWN_GREEN = 0.21586050011389926f;

    RenderPipeline::RenderMeshItem MakeItem(uint32_t mesh, float z, float scale, uint32_t material_index)
    {
        RenderPipeline::RenderMeshItem item;
        item.world = Multiply(MakeScaling({scale, scale, scale}), MakeTranslation({0.0f, 0.0f, z}));
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = mesh;
        item.material_first = material_index;
        item.material_count = 1;
        return item;
    }

    Guid ParseGuid(const char* text)
    {
        const auto guid = Guid::Parse(text);
        REQUIRE(guid.has_value());
        return *guid;
    }
}

TEST_CASE("the depth buffer uses D32_FLOAT_S8X24_UINT with Reverse-Z")
{
    DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
    CHECK(fixture.GetDepthFormat() == Rhi::Format::D32FloatS8X24Uint);

    // カメラの前に、手前の小さい立方体（既知のアルベド）と、奥の大きい球（白）を重ねる。手前を先に、奥を後に描く。
    // 深度テストが無い、または Reverse-Z の比較が逆なら、後から描いた白が残る。
    RenderPipeline::RenderScene scene;
    scene.camera =
        RenderPipeline::RenderCamera{.camera = RenderPipeline::Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0})};
    scene.materials.push_back({.asset = {.guid = ParseGuid(NEAR_MATERIAL_GUID), .file_id = MATERIAL_FILE_ID}});
    scene.materials.push_back({.asset = {.guid = ParseGuid(FAR_MATERIAL_GUID), .file_id = MATERIAL_FILE_ID}});
    scene.meshes.push_back(MakeItem(DeferredFixture::CUBE_MESH, -1.0f, 2.0f, 0));
    scene.meshes.push_back(MakeItem(DeferredFixture::SPHERE_MESH, 2.0f, 6.0f, 1));

    const Tests::DeferredFrame frame =
        fixture.Render(scene, RenderPipeline::DrawMode::Shaded, RenderPipeline::DebugViewMode::Albedo);
    REQUIRE(frame.debug_view.width == TARGET_SIZE);
    const float green = frame.debug_view.At(TARGET_SIZE / 2, TARGET_SIZE / 2, 1);
    CHECK(std::abs(green - KNOWN_GREEN) < 0.02f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

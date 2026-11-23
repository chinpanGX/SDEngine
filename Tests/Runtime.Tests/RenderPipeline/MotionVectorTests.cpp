#include <cmath>
#include <cstdint>

#include <doctest/doctest.h>

#include "Common/Tolerances.h"
#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/RenderScene.h"

#include "DeferredTestFixture.h"

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::DeferredFixture;

    constexpr uint32_t WIDTH = 320;
    constexpr uint32_t HEIGHT = 180;
    constexpr float CAMERA_DISTANCE = 5.0f;
    constexpr float CUBE_SCALE = 2.0f;
    constexpr float SHIFT_PIXELS = 8.0f;

    // 前を向く面（z = -1）の、カメラからの距離で、世界の x の移動を画素の移動にそろえる。
    float WorldShiftForPixels(float pixels, const RenderPipeline::Camera& camera)
    {
        const float face_distance = CAMERA_DISTANCE - CUBE_SCALE * 0.5f;
        const float tan_half = std::tan(camera.fov_y * 0.5f);
        return pixels * face_distance * 2.0f * tan_half / static_cast<float>(HEIGHT);
    }

    RenderPipeline::RenderScene MakeScene(float shift, bool previous_differs)
    {
        RenderPipeline::RenderScene scene;
        scene.camera = RenderPipeline::RenderCamera{
            .camera = RenderPipeline::Camera::LookAt({0, 0, -CAMERA_DISTANCE}, {0, 0, 0}, {0, 1, 0})};
        RenderPipeline::RenderMeshItem item;
        const Matrix4x4 scaling = MakeScaling({CUBE_SCALE, CUBE_SCALE, CUBE_SCALE});
        item.world = Multiply(scaling, MakeTranslation({shift, 0, 0}));
        item.previous_world = previous_differs ? scaling : item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        scene.meshes.push_back(item);
        return scene;
    }
}

TEST_CASE("motion vectors are the UV difference between this and the previous frame")
{
    DeferredFixture fixture(WIDTH, HEIGHT);
    // 画面の中央の箱が、前のフレームより x に 8 画素ぶん動いた。
    const RenderPipeline::RenderScene scene = MakeScene(0.0f, false);
    const float shift = WorldShiftForPixels(SHIFT_PIXELS, scene.camera->camera);
    const RenderPipeline::RenderScene moved = MakeScene(shift, true);
    const Tests::DeferredFrame frame = fixture.Render(moved);

    const uint32_t x = WIDTH / 2;
    const uint32_t y = HEIGHT / 2;
    const double tolerance = Tests::GetTolerance("motion_vector.error_pixels");
    // 値は UV の単位（右が +u、下が +v）。今のフレームの位置 - 前のフレームの位置。
    const double expected_u = SHIFT_PIXELS / static_cast<double>(WIDTH);
    CHECK(std::abs(frame.motion_vectors.At(x, y, 0) - expected_u) * WIDTH <= tolerance);
    CHECK(std::abs(frame.motion_vectors.At(x, y, 1)) * HEIGHT <= tolerance);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("motion vectors are zero for a static object")
{
    DeferredFixture fixture(WIDTH, HEIGHT);
    const Tests::DeferredFrame frame = fixture.Render(MakeScene(0.0f, false));
    const double tolerance = Tests::GetTolerance("motion_vector.error_pixels");
    CHECK(std::abs(frame.motion_vectors.At(WIDTH / 2, HEIGHT / 2, 0)) * WIDTH <= tolerance);
    CHECK(std::abs(frame.motion_vectors.At(WIDTH / 2, HEIGHT / 2, 1)) * HEIGHT <= tolerance);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// 毎フレームのヒープ確保 0（NFR-11、D-ENG-37）。パスの登録とコンパイルは、2 フレーム目から確保しない。
TEST_CASE("the deferred passes register without heap allocation in steady state")
{
    DeferredFixture fixture(WIDTH, HEIGHT);
    const RenderPipeline::RenderScene scene = MakeScene(0.0f, false);
    for (int frame = 0; frame < 4; ++frame)
    {
        (void)fixture.Render(scene);
        if (frame >= 2)
        {
            CHECK(fixture.GetRegisterAllocationCount() == 0);
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

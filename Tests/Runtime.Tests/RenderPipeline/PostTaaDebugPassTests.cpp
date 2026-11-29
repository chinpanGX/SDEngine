#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Debug/PostTaaDebugPasses.h"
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
    // 8 ビットの出力の 1 段ぶん。動かない画素と、赤以外のチャンネルは、この幅で 0 とみなす。
    constexpr float ONE_STEP = 1.0f / 255.0f;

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

    template <typename Names> bool Contains(const Names& names, std::string_view name)
    {
        return std::find(names.begin(), names.end(), name) != names.end();
    }
}

TEST_CASE("post TAA debug passes are not in the graph when no mode is selected")
{
    DeferredFixture fixture(WIDTH, HEIGHT);
    (void)fixture.Render(MakeScene(0.0f, false));
    const auto& names = fixture.GetExecutedPassNames();
    CHECK_FALSE(Contains(names, "Motion Vectors Debug"));
    CHECK_FALSE(Contains(names, "TAA History Rejection Debug"));
    CHECK_FALSE(Contains(names, "Exposure Histogram Debug"));
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("post TAA motion vectors display shows +x motion as red")
{
    DeferredFixture fixture(WIDTH, HEIGHT);
    const RenderPipeline::RenderScene scene = MakeScene(0.0f, false);
    const float shift = WorldShiftForPixels(SHIFT_PIXELS, scene.camera->camera);
    const Tests::DeferredFrame frame = fixture.Render(MakeScene(shift, true), RenderPipeline::DrawMode::Shaded,
                                                      RenderPipeline::DebugViewMode::MotionVectors);

    CHECK(Contains(fixture.GetExecutedPassNames(), "Motion Vectors Debug"));
    const uint32_t x = WIDTH / 2;
    const uint32_t y = HEIGHT / 2;
    // 長さ 8/320 の +u の動きは、色相 0（赤）で、明るさが 0 より大きい。
    CHECK(frame.output.At(x, y, 0) > 3.0f * ONE_STEP);
    CHECK(frame.output.At(x, y, 1) <= ONE_STEP);
    CHECK(frame.output.At(x, y, 2) <= ONE_STEP);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("post TAA motion vectors display shows a static object as black")
{
    DeferredFixture fixture(WIDTH, HEIGHT);
    const Tests::DeferredFrame frame = fixture.Render(MakeScene(0.0f, false), RenderPipeline::DrawMode::Shaded,
                                                      RenderPipeline::DebugViewMode::MotionVectors);
    for (uint32_t channel = 0; channel < 3; ++channel)
    {
        CHECK(frame.output.At(WIDTH / 2, HEIGHT / 2, channel) <= ONE_STEP);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("post TAA exposure histogram overlays only when the panel and the view both allow it")
{
    CHECK(RenderPipeline::ShouldOverlayExposureHistogram(true, true));
    CHECK_FALSE(RenderPipeline::ShouldOverlayExposureHistogram(true, false));
    CHECK_FALSE(RenderPipeline::ShouldOverlayExposureHistogram(false, true));
    CHECK_FALSE(RenderPipeline::ShouldOverlayExposureHistogram(false, false));
}

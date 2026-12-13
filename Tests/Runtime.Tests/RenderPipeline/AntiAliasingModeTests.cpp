#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "RenderPipeline/AntiAliasingMode.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/PostProcess/FinalPass.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/RenderView.h"
#include "Scene/Camera.h"

#include "DeferredTestFixture.h"

// アンチエイリアスの種類（None、FXAA、TAA）。保存の値と、種類ごとに足すパスを確かめる。

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::DeferredFixture;

    constexpr uint32_t TARGET_SIZE = 64;

    bool HasPass(const std::vector<std::string>& names, const std::string& name)
    {
        return std::ranges::find(names, name) != names.end();
    }

    // 箱 1 つと、EV100 = 0 の露出のカメラ。
    RenderPipeline::RenderScene MakeCubeScene(RenderPipeline::AntiAliasingMode mode)
    {
        const RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({0, 0, -5.0f}, {0, 0, 0}, {0, 1, 0});
        RenderPipeline::RenderScene scene;
        scene.camera = RenderPipeline::RenderCamera{.camera = camera,
                                                    .previous_camera = camera,
                                                    .aperture = 1.0f,
                                                    .shutter_speed = 1.0f,
                                                    .iso = 100.0f,
                                                    .anti_aliasing = mode};
        scene.uniform_environment = Float3{1.0f, 1.0f, 1.0f};
        RenderPipeline::RenderMeshItem item;
        item.world = MakeScaling({1.0f, 1.0f, 1.0f});
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        scene.meshes.push_back(item);
        return scene;
    }
}

TEST_CASE("FXAA keeps its explicit enum value after TAA and TAA stays the default anti-aliasing")
{
    // 保存の値は、足した順（None 0、TAA 1、FXAA 2）で固定する。Inspector の並びとは別。
    CHECK(static_cast<int32_t>(RenderPipeline::AntiAliasingMode::None) == 0);
    CHECK(static_cast<int32_t>(RenderPipeline::AntiAliasingMode::TemporalAntiAliasing) == 1);
    CHECK(static_cast<int32_t>(RenderPipeline::AntiAliasingMode::FastApproximateAntiAliasing) == 2);
    CHECK(static_cast<int32_t>(Scene::CameraAntialiasing::FastApproximateAntiAliasing) == 2);
    CHECK(Scene::Camera{}.antialiasing == Scene::CameraAntialiasing::TemporalAntiAliasing);
}

TEST_CASE("each anti-aliasing mode adds exactly the expected passes")
{
    struct Row
    {
        RenderPipeline::AntiAliasingMode mode;
        bool fxaa;
        bool taa;
    };
    const Row rows[] = {
        {RenderPipeline::AntiAliasingMode::None, false, false},
        {RenderPipeline::AntiAliasingMode::FastApproximateAntiAliasing, true, false},
        {RenderPipeline::AntiAliasingMode::TemporalAntiAliasing, false, true},
    };
    for (const Row& row : rows)
    {
        CAPTURE(static_cast<int32_t>(row.mode));
        RenderPipeline::RenderView view;
        view.anti_aliasing = row.mode;
        CHECK(RenderPipeline::SelectFinalPassFeatures(view).fxaa == row.fxaa);

        DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
        (void)fixture.Render(MakeCubeScene(row.mode));
        const std::vector<std::string> names = fixture.GetExecutedPassNames();
        CHECK(HasPass(names, "Final"));
        CHECK(HasPass(names, "FXAA") == row.fxaa);
        CHECK(HasPass(names, "Temporal Anti-Aliasing") == row.taa);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

TEST_CASE("FXAA is not selected when exposure and post-processing are skipped")
{
    RenderPipeline::RenderView view;
    view.anti_aliasing = RenderPipeline::AntiAliasingMode::FastApproximateAntiAliasing;
    view.skip_exposure_and_post = true;
    CHECK_FALSE(RenderPipeline::SelectFinalPassFeatures(view).fxaa);
}

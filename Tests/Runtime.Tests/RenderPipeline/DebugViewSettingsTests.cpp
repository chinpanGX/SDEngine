#include <algorithm>
#include <string>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Debug/DebugViewSettings.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/RenderScene.h"

#include "DeferredTestFixture.h"

// 描画モードとデバッグ表示の設定（FR-SV-08）と、DeferredRenderer がモードに合わせて登録するパス。

namespace
{
    using namespace SDEngine;
    using RenderPipeline::DebugViewMode;
    using RenderPipeline::DebugViewSettings;
    using RenderPipeline::DrawMode;

    bool Contains(const std::vector<std::string>& names, const char* name)
    {
        return std::find(names.begin(), names.end(), name) != names.end();
    }

    RenderPipeline::RenderScene MakeScene()
    {
        RenderPipeline::RenderScene scene;
        scene.camera =
            RenderPipeline::RenderCamera{.camera = RenderPipeline::Camera::LookAt({0, 0, -3}, {0, 0, 0}, {0, 1, 0})};
        RenderPipeline::RenderMeshItem item;
        item.world = Matrix4x4{};
        item.previous_world = item.world;
        item.model = Tests::DeferredFixture::BUILTIN_MODEL;
        item.mesh = Tests::DeferredFixture::CUBE_MESH;
        scene.meshes.push_back(item);
        return scene;
    }
}

TEST_CASE("changing the draw mode or the debug view mode increases the revision")
{
    DebugViewSettings settings;
    CHECK(settings.GetDrawMode(1) == DrawMode::Shaded);
    CHECK(settings.GetDebugViewMode(1) == DebugViewMode::None);
    const uint64_t initial = settings.GetRevision();
    CHECK(settings.SetDrawMode(1, DrawMode::Wireframe));
    CHECK(settings.GetRevision() > initial);
    const uint64_t after_draw_mode = settings.GetRevision();
    CHECK(settings.SetDebugViewMode(1, DebugViewMode::Normal));
    CHECK(settings.GetRevision() > after_draw_mode);
    CHECK(settings.GetDrawMode(1) == DrawMode::Wireframe);
    CHECK(settings.GetDebugViewMode(1) == DebugViewMode::Normal);
}

TEST_CASE("setting the same value does not change the revision")
{
    DebugViewSettings settings;
    settings.SetDebugViewMode(1, DebugViewMode::Albedo);
    const uint64_t revision = settings.GetRevision();
    CHECK_FALSE(settings.SetDebugViewMode(1, DebugViewMode::Albedo));
    CHECK_FALSE(settings.SetDrawMode(1, DrawMode::Shaded));
    CHECK(settings.GetRevision() == revision);
}

TEST_CASE("the settings are kept per view")
{
    DebugViewSettings settings;
    settings.SetDrawMode(1, DrawMode::ShadedWireframe);
    CHECK(settings.GetDrawMode(2) == DrawMode::Shaded);
    CHECK(settings.GetDrawMode(1) == DrawMode::ShadedWireframe);
}

TEST_CASE("a debug view replaces Deferred Lighting and Tonemap, and wireframe skips the shaded passes")
{
    Tests::DeferredFixture fixture(64, 64);
    const RenderPipeline::RenderScene scene = MakeScene();

    (void)fixture.Render(scene);
    CHECK(Contains(fixture.GetExecutedPassNames(), "Tonemap"));
    CHECK(Contains(fixture.GetExecutedPassNames(), "Deferred Lighting"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "Debug View"));

    (void)fixture.Render(scene, DrawMode::Shaded, DebugViewMode::Albedo);
    CHECK(Contains(fixture.GetExecutedPassNames(), "Debug View"));
    CHECK(Contains(fixture.GetExecutedPassNames(), "GBuffer"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "Tonemap"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "Deferred Lighting"));

    (void)fixture.Render(scene, DrawMode::Wireframe, DebugViewMode::None);
    CHECK(Contains(fixture.GetExecutedPassNames(), "Wireframe"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "GBuffer"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "Tonemap"));

    (void)fixture.Render(scene, DrawMode::ShadedWireframe, DebugViewMode::None);
    CHECK(Contains(fixture.GetExecutedPassNames(), "Tonemap"));
    CHECK(Contains(fixture.GetExecutedPassNames(), "Wireframe"));
    CHECK(fixture.GetDebugMessageCount() == 0);
}

#include <algorithm>
#include <string>

#include <doctest/doctest.h>

#include "Core/DebugPanel.h"
#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Debug/DebugViewSettings.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"
#include "RenderPipeline/RenderScene.h"

#include "DeferredTestFixture.h"

// 描画モードとデバッグ表示の設定（FR-SV-08）と、DeferredRenderer がモードに合わせて登録するパス。

namespace
{
    using namespace SDEngine;
    using RenderPipeline::DebugViewMode;
    using RenderPipeline::DebugViewSettings;
    using RenderPipeline::DrawMode;

    // トーンマップは、Uber パスの Color Grading LUT の適用に入っている（D-PP-01、FR-PP-01）。
    constexpr const char* TONEMAP_PASS = "Uber";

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
    CHECK(Contains(fixture.GetExecutedPassNames(), TONEMAP_PASS));
    CHECK(Contains(fixture.GetExecutedPassNames(), "Deferred Lighting"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "Debug View"));

    (void)fixture.Render(scene, DrawMode::Shaded, DebugViewMode::Albedo);
    CHECK(Contains(fixture.GetExecutedPassNames(), "Debug View"));
    CHECK(Contains(fixture.GetExecutedPassNames(), "GBuffer"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), TONEMAP_PASS));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "Deferred Lighting"));

    (void)fixture.Render(scene, DrawMode::Wireframe, DebugViewMode::None);
    CHECK(Contains(fixture.GetExecutedPassNames(), "Wireframe"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "GBuffer"));
    CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), TONEMAP_PASS));

    (void)fixture.Render(scene, DrawMode::ShadedWireframe, DebugViewMode::None);
    CHECK(Contains(fixture.GetExecutedPassNames(), TONEMAP_PASS));
    CHECK(Contains(fixture.GetExecutedPassNames(), "Wireframe"));
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// FR-DBG-07: Material と Lighting のパネルは Scene View と同じ DebugViewSettings を読み書きする（Q-DBG-04）。
TEST_CASE("the Material and Lighting panels share the Scene View debug view setting")
{
    constexpr int32_t VIEW = 7;
    DebugViewSettings settings;
    RenderPipeline::SetMaterialDebugPanelSource(&settings, VIEW);
    RenderPipeline::SetLightingDebugPanelSource(&settings, VIEW, {});
    DebugPanels panels;
    IDebugPanel* material = panels.Find("Material");
    IDebugPanel* lighting = panels.Find("Lighting");
    REQUIRE(material != nullptr);
    REQUIRE(lighting != nullptr);

    // パネルで変える -> Scene View の値が変わる。
    CHECK(material->SetWidget("view", "Metallic"));
    CHECK(settings.GetDebugViewMode(VIEW) == DebugViewMode::Metallic);
    CHECK(lighting->SetWidget("view", "Shadow Cascades"));
    CHECK(settings.GetDebugViewMode(VIEW) == DebugViewMode::ShadowCascades);
    CHECK_FALSE(material->SetWidget("view", "Shadow Cascades"));
    CHECK_FALSE(material->SetWidget("other", "Albedo"));

    // Scene View（ツールバー）で変える -> パネルの値が変わる。同時選択は無いので、他方のパネルは None。
    settings.SetDebugViewMode(VIEW, DebugViewMode::AmbientOcclusion);
    DebugValueWriter material_values;
    material->WriteValues(material_values);
    CHECK(material_values.GetValues()["view"] == "Ambient Occlusion");
    DebugValueWriter lighting_values;
    lighting->WriteValues(lighting_values);
    CHECK(lighting_values.GetValues()["view"] == "None");

    settings.SetDebugViewMode(VIEW, DebugViewMode::LightingOnly);
    DebugValueWriter lighting_only;
    lighting->WriteValues(lighting_only);
    CHECK(lighting_only.GetValues()["view"] == "Lighting Only");

    RenderPipeline::SetMaterialDebugPanelSource(nullptr, 0);
    RenderPipeline::SetLightingDebugPanelSource(nullptr, 0, {});
}

TEST_CASE("the Lighting panel shows dropped_light_count read-only")
{
    DebugViewSettings settings;
    RenderPipeline::LightingStats stats{.dropped_light_count = 5, .is_valid = true};
    RenderPipeline::SetLightingDebugPanelSource(&settings, 0, [&stats] { return stats; });
    DebugPanels panels;
    IDebugPanel* lighting = panels.Find("Lighting");
    REQUIRE(lighting != nullptr);

    DebugValueWriter writer;
    lighting->WriteValues(writer);
    CHECK(writer.GetValues()["dropped_light_count"] == 5);
    CHECK_FALSE(lighting->SetWidget("dropped_light_count", 9));

    stats.is_valid = false;
    DebugValueWriter invalid;
    lighting->WriteValues(invalid);
    CHECK_FALSE(invalid.GetValues().contains("dropped_light_count"));
    RenderPipeline::SetLightingDebugPanelSource(nullptr, 0, {});
}

TEST_CASE("Lighting Only and Shadow Cascades go through Deferred Lighting and Tonemap, the material views do not")
{
    Tests::DeferredFixture fixture(64, 64);
    const RenderPipeline::RenderScene scene = MakeScene();
    for (const DebugViewMode mode : {DebugViewMode::LightingOnly, DebugViewMode::ShadowCascades})
    {
        (void)fixture.Render(scene, DrawMode::Shaded, mode);
        CHECK(Contains(fixture.GetExecutedPassNames(), "Deferred Lighting"));
        CHECK(Contains(fixture.GetExecutedPassNames(), TONEMAP_PASS));
        CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), "Debug View"));
    }
    for (const DebugViewMode mode :
         {DebugViewMode::Smoothness, DebugViewMode::Metallic, DebugViewMode::AmbientOcclusion})
    {
        (void)fixture.Render(scene, DrawMode::Shaded, mode);
        CHECK(Contains(fixture.GetExecutedPassNames(), "Debug View"));
        CHECK_FALSE(Contains(fixture.GetExecutedPassNames(), TONEMAP_PASS));
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

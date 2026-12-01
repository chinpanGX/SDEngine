#include <cstdint>
#include <string>
#include <unordered_map>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestGuid.h"
#include "Core/DebugPanel.h"
#include "Core/Guid.h"
#include "RenderPipeline/Debug/VolumeDebugPanel.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideA.h"
#include "RenderPipeline/Volume/VolumeBlendTrace.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// 「Volume」パネルの値が、VolumeManager の CPU テスト（VolumeBlendTests）と同じ期待値と一致する。
// 配置は Global Volume（t = 1）のあとに、Hall_Box（Local の球。t = 0.36）を
// 適用する。球の半径 1、blendDistance 10、カメラは球の中心から 9（球の面から 8）なので、
// t = 1 - 8^2 / 10^2 = 0.36。strength は 0.6 と 1.2 から 0.6 + (1.2 - 0.6) * 0.36 = 0.816、amount は Default
// Profile の 0.7 と 0.9 から 0.7 + (0.9 - 0.7) * 0.36 = 0.772。許容値は 1e-5。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::TestGuid;

    // Volume のエンティティの名前（RenderScene は名前を持たず、パネルが GUID で引く）。
    std::string NameOf(const Guid& entity)
    {
        static const std::unordered_map<Guid, std::string, GuidHash> NAMES = {{TestGuid(1), "Global Volume"},
                                                                              {TestGuid(2), "Hall_Box"},
                                                                              {TestGuid(3), "OtherLayer"},
                                                                              {TestGuid(4), "FarAway"}};
        const auto found = NAMES.find(entity);
        return found == NAMES.end() ? std::string() : found->second;
    }

    constexpr double TOLERANCE = 1e-5;

    VolumeProfile MakeProfile(float strength, bool strength_override, float amount, bool amount_override)
    {
        VolumeProfile profile;
        DummyOverrideA& component = profile.Add<DummyOverrideA>();
        component.strength.value = strength;
        component.strength.override_state = strength_override;
        component.amount.value = amount;
        component.amount.override_state = amount_override;
        return profile;
    }

    struct Layout
    {
        VolumeProfile default_profile = MakeProfile(1.0f, false, 0.7f, true);
        VolumeProfile global_profile = MakeProfile(0.6f, true, 0.0f, false);
        VolumeProfile hall_profile = MakeProfile(1.2f, true, 0.9f, true);
        RenderScene scene;

        Layout()
        {
            scene.cameras.push_back({.fixed_name = "Main Camera", .position = {9.0f, 0.0f, 0.0f}, .volume_mask = 0x1u});

            VolumeInput global;
            global.entity = TestGuid(1);
            global.profile = &global_profile;
            global.registration_order = 0;
            scene.volumes.push_back(global);

            VolumeInput hall;
            hall.entity = TestGuid(2);
            hall.mode = VolumeMode::Local;
            hall.shape = VolumeShape::Sphere;
            hall.radius = 1.0f;
            hall.blend_distance = 10.0f;
            hall.priority = 10.0f;
            hall.profile = &hall_profile;
            hall.registration_order = 1;
            scene.volumes.push_back(hall);

            // Volume Mask（Layer 0 だけ）を通らない。
            VolumeInput other_layer;
            other_layer.entity = TestGuid(3);
            other_layer.layer = 3;
            other_layer.profile = &global_profile;
            other_layer.registration_order = 2;
            scene.volumes.push_back(other_layer);

            // blendDistance の外（t = 0 で、適用しない）。
            VolumeInput far_away;
            far_away.entity = TestGuid(4);
            far_away.mode = VolumeMode::Local;
            far_away.shape = VolumeShape::Sphere;
            far_away.radius = 1.0f;
            far_away.blend_distance = 2.0f;
            far_away.profile = &global_profile;
            far_away.registration_order = 3;
            scene.volumes.push_back(far_away);
        }
    };

    // parameter と source の行の {value, override}。無ければ null の値。
    const nlohmann::json* FindParameterRow(const nlohmann::json& rows, const std::string& parameter,
                                           const std::string& source)
    {
        for (const nlohmann::json& row : rows)
        {
            if (row[0] == parameter && row[1] == source)
            {
                return &row;
            }
        }
        return nullptr;
    }

    // パネルを作り、Layout を渡して値を書かせる。
    nlohmann::json WriteValues(Layout& layout, DebugPanels& panels)
    {
        SetVolumeDebugPanelSource(
            {.scene = &layout.scene, .default_profile = &layout.default_profile, .entity_name = NameOf});
        IDebugPanel* panel = panels.Find("Volume");
        REQUIRE(panel != nullptr);
        REQUIRE(panel->SetWidget("component", "DummyOverrideA"));
        DebugValueWriter writer;
        panel->WriteValues(writer);
        SetVolumeDebugPanelSource({});
        return writer.GetValues();
    }
}

TEST_CASE("VolumeBlendTrace records the Default values and the applied volumes with t > 0")
{
    Layout layout;
    VolumeManager manager;
    VolumeBlendTrace trace;
    manager.SetDefaultProfile(&layout.default_profile);
    manager.SetTrace(&trace);
    VolumeStack stack;
    manager.Update(stack, layout.scene.volumes, Vector3{9.0f, 0.0f, 0.0f}, LayerMask{0x1u});

    // Global Volume と Hall_Box だけ（OtherLayer は Mask の外、FarAway は t = 0）。適用した順。
    REQUIRE(trace.GetSteps().size() == 2);
    CHECK(trace.GetSteps()[0].volume_index == 0);
    CHECK(trace.GetSteps()[0].influence == doctest::Approx(1.0).epsilon(TOLERANCE));
    CHECK(trace.GetSteps()[1].volume_index == 1);
    CHECK(trace.GetSteps()[1].influence == doctest::Approx(0.36).epsilon(TOLERANCE));

    // Default は、既定値を Default Profile で上書きしたもの。
    const DummyOverrideA& defaults = trace.GetDefaults().Get<DummyOverrideA>();
    CHECK(defaults.strength.value == doctest::Approx(1.0).epsilon(TOLERANCE));
    CHECK(defaults.amount.value == doctest::Approx(0.7).epsilon(TOLERANCE));
    CHECK(stack.Get<DummyOverrideA>().strength.value == doctest::Approx(0.816).epsilon(TOLERANCE));

    // 記録は Update のたびに作り直す。trace を外せば、記録は変わらない。
    manager.Update(stack, {}, Vector3{}, LayerMask{});
    CHECK(trace.GetSteps().empty());
    manager.SetTrace(nullptr);
    manager.Update(stack, layout.scene.volumes, Vector3{9.0f, 0.0f, 0.0f}, LayerMask{0x1u});
    CHECK(trace.GetSteps().empty());
}

TEST_CASE("the Volume panel is registered with two enums and two tables")
{
    const nlohmann::json definition = WriteDebugPanelDefinition("Volume");
    REQUIRE(definition.is_object());
    const nlohmann::json& widgets = definition["widgets"];
    REQUIRE(widgets.size() == 4);
    CHECK(widgets[0]["name"] == "camera");
    CHECK(widgets[0]["ftype"] == "enum");
    CHECK(widgets[1]["name"] == "component");
    CHECK(widgets[2]["name"] == "volumes");
    CHECK(widgets[2]["widget"] == "table");
    CHECK(widgets[3]["name"] == "parameters");
    CHECK(widgets[3]["widget"] == "table");
}

TEST_CASE("the Volume panel writes the Influence of the volumes in application order")
{
    Layout layout;
    DebugPanels panels;
    const nlohmann::json values = WriteValues(layout, panels);

    CHECK(values["camera"] == "Main Camera");
    CHECK(values["component"] == "DummyOverrideA");
    const nlohmann::json& volumes = values["volumes"];
    REQUIRE(volumes.size() == 2);
    CHECK(volumes[0][0] == "Global Volume");
    CHECK(volumes[0][1] == "Global");
    CHECK(volumes[0][2].get<double>() == doctest::Approx(0.0).epsilon(TOLERANCE));
    CHECK(volumes[0][3].get<double>() == doctest::Approx(1.0).epsilon(TOLERANCE));
    CHECK(volumes[0][4].get<double>() == doctest::Approx(1.0).epsilon(TOLERANCE));
    CHECK(volumes[0][5] == "");
    CHECK(volumes[1][0] == "Hall_Box");
    CHECK(volumes[1][1] == "Local");
    CHECK(volumes[1][2].get<double>() == doctest::Approx(10.0).epsilon(TOLERANCE));
    CHECK(volumes[1][4].get<double>() == doctest::Approx(0.36).epsilon(TOLERANCE));
    CHECK(volumes[1][5] == "in blend range");
}

TEST_CASE("the Volume panel writes Default, the value and override of each volume, and Result of each parameter")
{
    Layout layout;
    DebugPanels panels;
    const nlohmann::json values = WriteValues(layout, panels);
    const nlohmann::json& rows = values["parameters"];

    // strength: Default 1.0（override なし）、Global Volume 0.6、Hall_Box 1.2、Result 0.816。
    const nlohmann::json* strength_default = FindParameterRow(rows, "strength", "Default");
    const nlohmann::json* strength_global = FindParameterRow(rows, "strength", "Global Volume");
    const nlohmann::json* strength_hall = FindParameterRow(rows, "strength", "Hall_Box");
    const nlohmann::json* strength_result = FindParameterRow(rows, "strength", "Result");
    REQUIRE(strength_default != nullptr);
    REQUIRE(strength_global != nullptr);
    REQUIRE(strength_hall != nullptr);
    REQUIRE(strength_result != nullptr);
    CHECK((*strength_default)[2].get<double>() == doctest::Approx(1.0).epsilon(TOLERANCE));
    CHECK((*strength_global)[2].get<double>() == doctest::Approx(0.6).epsilon(TOLERANCE));
    CHECK((*strength_global)[3] == true);
    CHECK((*strength_hall)[2].get<double>() == doctest::Approx(1.2).epsilon(TOLERANCE));
    CHECK((*strength_hall)[3] == true);
    CHECK((*strength_result)[2].get<double>() == doctest::Approx(0.816).epsilon(TOLERANCE));

    // amount: Default 0.7、Global Volume は override なし（値は出さない）、Hall_Box 0.9、Result 0.772。
    const nlohmann::json* amount_default = FindParameterRow(rows, "amount", "Default");
    const nlohmann::json* amount_global = FindParameterRow(rows, "amount", "Global Volume");
    const nlohmann::json* amount_hall = FindParameterRow(rows, "amount", "Hall_Box");
    const nlohmann::json* amount_result = FindParameterRow(rows, "amount", "Result");
    REQUIRE(amount_default != nullptr);
    REQUIRE(amount_global != nullptr);
    REQUIRE(amount_hall != nullptr);
    REQUIRE(amount_result != nullptr);
    CHECK((*amount_default)[2].get<double>() == doctest::Approx(0.7).epsilon(TOLERANCE));
    CHECK((*amount_global)[2] == "-");
    CHECK((*amount_global)[3] == false);
    CHECK((*amount_hall)[2].get<double>() == doctest::Approx(0.9).epsilon(TOLERANCE));
    CHECK((*amount_result)[2].get<double>() == doctest::Approx(0.772).epsilon(TOLERANCE));

    // 色は #RRGGBB（Default の tint は白）。
    const nlohmann::json* tint_result = FindParameterRow(rows, "tint", "Result");
    REQUIRE(tint_result != nullptr);
    CHECK((*tint_result)[2] == "#FFFFFF");
}

TEST_CASE("the Volume panel writes nothing without a source, and takes only the cameras and components it has")
{
    DebugPanels panels;
    IDebugPanel* panel = panels.Find("Volume");
    REQUIRE(panel != nullptr);
    DebugValueWriter without_source;
    panel->WriteValues(without_source);
    CHECK(without_source.GetValues().empty());

    Layout layout;
    layout.scene.cameras.push_back(
        {.fixed_name = "Main Camera", .position = {0.0f, 0.0f, 0.0f}, .volume_mask = 0xFFFFFFFFu});
    layout.scene.cameras.push_back(
        {.fixed_name = "Scene View", .position = {9.0f, 0.0f, 0.0f}, .volume_mask = 0xFFFFFFFFu});
    int32_t changed = 0;
    SetVolumeDebugPanelSource({.scene = &layout.scene,
                               .default_profile = &layout.default_profile,
                               .entity_name = NameOf,
                               .on_definition_changed = [&changed] { ++changed; }});
    // 名前が重なる 2 つ目には番号が付く。知らない名前は受け取らない。
    CHECK(panel->SetWidget("camera", "Main Camera (2)"));
    CHECK_FALSE(panel->SetWidget("camera", "Nothing"));
    CHECK_FALSE(panel->SetWidget("component", "Nothing"));
    CHECK_FALSE(panel->SetWidget("camera", 1));
    CHECK(panel->SetWidget("camera", "Scene View"));
    CHECK(panel->SetWidget("component", "DummyOverrideA"));

    // Scene View（全 Layer）は、カメラの位置から Volume を見る。
    DebugValueWriter writer;
    panel->WriteValues(writer);
    SetVolumeDebugPanelSource({});
    CHECK(writer.GetValues()["camera"] == "Scene View");
    // 候補が定義を作ったときと変わったので、定義の作り直しを頼む（候補が変わったのは、定義を作ってから）。
    CHECK(changed == 1);
    // Scene View は全 Layer なので、OtherLayer（Layer 3）も入る。
    CHECK(writer.GetValues()["volumes"].size() == 3);
}

TEST_CASE("the Volume panel writes the entity of each Volume and whether its Profile has the selected component")
{
    Layout layout;
    DebugPanels panels;
    const nlohmann::json values = WriteValues(layout, panels);
    const nlohmann::json& volumes = values["volumes"];
    REQUIRE(volumes.size() >= 2);
    bool found_global = false;
    bool found_hall = false;
    for (const nlohmann::json& row : volumes)
    {
        REQUIRE(row.size() == 8);
        if (row[0] == "Global Volume")
        {
            found_global = true;
            CHECK(row[6] == TestGuid(1).ToString());
            CHECK(row[7] == true);
        }
        if (row[0] == "Hall_Box")
        {
            found_hall = true;
            CHECK(row[6] == TestGuid(2).ToString());
            CHECK(row[7] == true);
        }
    }
    CHECK(found_global);
    CHECK(found_hall);

    // Profile に無い Component を選ぶと、どの Volume も持たない。
    SetVolumeDebugPanelSource(
        {.scene = &layout.scene, .default_profile = &layout.default_profile, .entity_name = NameOf});
    IDebugPanel* panel = panels.Find("Volume");
    REQUIRE(panel != nullptr);
    REQUIRE(panel->SetWidget("component", "DummyOverrideB"));
    DebugValueWriter writer;
    panel->WriteValues(writer);
    SetVolumeDebugPanelSource({});
    for (const nlohmann::json& row : writer.GetValues()["volumes"])
    {
        CHECK(row[7] == false);
    }
}

TEST_CASE("each subscription of the Volume panel keeps its own component")
{
    Layout layout;
    DebugPanels panels;
    SetVolumeDebugPanelSource(
        {.scene = &layout.scene, .default_profile = &layout.default_profile, .entity_name = NameOf});
    IDebugPanel* base = panels.Find("Volume");
    IDebugPanel* lighting = panels.Find("Volume@Lighting");
    REQUIRE(base != nullptr);
    REQUIRE(lighting != nullptr);
    REQUIRE(base != lighting);
    REQUIRE(base->SetWidget("component", "DummyOverrideA"));
    REQUIRE(lighting->SetWidget("component", "DummyOverrideB"));

    // 一方の選択は、もう一方を変えない。
    DebugValueWriter base_writer;
    base->WriteValues(base_writer);
    DebugValueWriter lighting_writer;
    lighting->WriteValues(lighting_writer);
    SetVolumeDebugPanelSource({});
    CHECK(base_writer.GetValues()["component"] == "DummyOverrideA");
    CHECK(lighting_writer.GetValues()["component"] == "DummyOverrideB");
}

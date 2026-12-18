#include <optional>
#include <ostream>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/Guid.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Light.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "TimeOfDay.h"

namespace
{
    const SDEngine::FieldInfo& Field(const SDEngine::ComponentTypeInfo& type, const char* name)
    {
        const auto field = type.FindField(name);
        REQUIRE_MESSAGE(field.has_value(), name);
        return field->get();
    }
}

// C++ の構造体の既定値と、型情報の既定値と、メタ情報
TEST_CASE("TimeOfDay defaults match the registered type info")
{
    const SDEngine::Scene::TimeOfDay defaults;
    CHECK(defaults.time == 0.5f);
    CHECK(defaults.day_length == 120.0f);
    CHECK(defaults.sun_source == SDEngine::EntityRef{});
    CHECK(defaults.orbit_tilt == 35.0f);
    CHECK(SDEngine::Scene::TimeOfDay::MIN_DAY_LENGTH == 1.0f);

    const auto info = SDEngine::TypeRegistry::Get().FindComponent("TimeOfDay");
    REQUIRE(info.has_value());
    const SDEngine::ComponentTypeInfo& type = info->get();
    CHECK(type.class_id == 114);
    CHECK(type.category == "Rendering");

    CHECK(Field(type, "time").default_value() == nlohmann::json(0.5));
    CHECK(Field(type, "time").meta.range == SDEngine::FieldRange{0.0f, 1.0f});
    CHECK(Field(type, "dayLength").default_value() == nlohmann::json(120.0));
    CHECK(Field(type, "dayLength").meta.min == SDEngine::Scene::TimeOfDay::MIN_DAY_LENGTH);
    CHECK(Field(type, "dayLength").meta.unit == "sec");
    CHECK(Field(type, "sunSource").default_value().is_null());
    REQUIRE(Field(type, "sunSource").ref.has_value());
    CHECK(Field(type, "sunSource").ref->kind == SDEngine::RefKind::Entity);
    CHECK(Field(type, "orbitTilt").default_value() == nlohmann::json(35.0));
    CHECK(Field(type, "orbitTilt").meta.range == SDEngine::FieldRange{0.0f, 89.0f});
    CHECK(Field(type, "orbitTilt").meta.unit == "deg");
}

// C# のエディタが書いた .scene を読んで、同じバイト列で書き戻せる
TEST_CASE("the editor's time_of_day_basic scene is loaded and written back byte for byte")
{
    const std::string text =
        SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Scenes/time_of_day_basic.scene");
    REQUIRE_FALSE(text.empty());
    SDEngine::Scene::Scene scene;
    // シーンは Time Of Day を .h の GUID で指す。プロジェクトの GUID の表の代わりに、同じ対応を渡す。
    static constexpr std::string_view HEADER_GUID = "237f44e07dc94f0ea40f31ba6a3b0b00";
    const auto scripts = [](std::string_view guid) {
        return guid == HEADER_GUID ? std::optional<std::string>("TimeOfDay") : std::nullopt;
    };
    const auto script_guids = [](std::string_view type_name) {
        return type_name == "TimeOfDay" ? std::optional<std::string>(HEADER_GUID) : std::nullopt;
    };
    REQUIRE(SDEngine::Scene::LoadSceneYaml(scene, text, {}, scripts).has_value());

    const auto sun = scene.FindEntity(*SDEngine::Guid::Parse("b2b2b2b2b2b2b2b2b2b2b2b2b2b2b201"));
    const auto clock = scene.FindEntity(*SDEngine::Guid::Parse("b2b2b2b2b2b2b2b2b2b2b2b2b2b2b202"));
    REQUIRE(sun.has_value());
    REQUIRE(clock.has_value());
    const auto& time_of_day = clock->Get<SDEngine::Scene::TimeOfDay>();
    CHECK(time_of_day.time == 0.8125f);
    CHECK(time_of_day.day_length == 37.5f);
    CHECK(time_of_day.sun_source == SDEngine::EntityRef{*SDEngine::Guid::Parse("b2b2b2b2b2b2b2b2b2b2b2b2b2b2b201")});
    CHECK(time_of_day.orbit_tilt == 12.25f);

    const auto written = SDEngine::Scene::WriteSceneYaml(scene, script_guids);
    REQUIRE(written.has_value());
    CHECK(*written == text);
}

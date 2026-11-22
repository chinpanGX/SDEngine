#include <ostream>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestGuid.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Component.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/TestComponents.h"

using SDEngine::FieldError;
using SDEngine::Tests::TestGuid;

// 受け入れ条件 1: JSON への往復（FR-ECS-05）
TEST_CASE("a component round-trips through JSON by its type name")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(TestLamp{.mode = TestMode::Off, .intensity = 0.1f, .count = 7});

    const auto found = SDEngine::Scene::ComponentRegistry::Get().Find("TestLamp");
    REQUIRE(found.has_value());
    const SDEngine::Scene::ComponentOps& ops = found->get();
    CHECK(ops.GetTypeName() == "TestLamp");
    CHECK(ops.Has(*entity));

    const nlohmann::json written = ops.ToJson(*entity);
    ops.Remove(*entity);
    CHECK_FALSE(ops.Has(*entity));
    REQUIRE(ops.AddFromJson(*entity, written).has_value());
    CHECK(entity->Get<TestLamp>().intensity == 0.1f);
    CHECK(entity->Get<TestLamp>().mode == TestMode::Off);
    CHECK(entity->Get<TestLamp>().count == 7);
    CHECK(written["mode"] == "Off");
    CHECK(written.contains("spotAngle"));
    CHECK(written.size() == 4);
}

TEST_CASE("AddFromJson starts from the default value and writes only the fields that are given")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    const SDEngine::Scene::ComponentOps& ops = SDEngine::Scene::ComponentRegistry::Get().Find("TestLamp")->get();

    REQUIRE(ops.AddFromJson(*entity, nlohmann::json{{"count", 9}}).has_value());
    CHECK(entity->Get<TestLamp>().count == 9);
    CHECK(entity->Get<TestLamp>().intensity == 1.5f);
    CHECK(entity->Get<TestLamp>().mode == TestMode::On);
}

TEST_CASE("a failed AddFromJson does not add the component, with UnknownField or BadValue")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    const SDEngine::Scene::ComponentOps& ops = SDEngine::Scene::ComponentRegistry::Get().Find("TestLamp")->get();

    const auto unknown = ops.AddFromJson(*entity, nlohmann::json{{"nothing", 1}});
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error() == FieldError::UnknownField);
    CHECK_FALSE(ops.Has(*entity));

    const auto bad = ops.AddFromJson(*entity, nlohmann::json{{"intensity", "bright"}});
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error() == FieldError::BadValue);
    CHECK_FALSE(ops.Has(*entity));

    const auto bad_enum = ops.AddFromJson(*entity, nlohmann::json{{"mode", "Dim"}});
    REQUIRE_FALSE(bad_enum.has_value());
    CHECK(bad_enum.error() == FieldError::BadValue);

    const auto not_object = ops.AddFromJson(*entity, nlohmann::json::array());
    REQUIRE_FALSE(not_object.has_value());
    CHECK(not_object.error() == FieldError::BadValue);
}

TEST_CASE("SetFromJson changes only the given fields, and changes nothing when one of them fails")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(TestLamp{});
    const SDEngine::Scene::ComponentOps& ops = SDEngine::Scene::ComponentRegistry::Get().Find("TestLamp")->get();

    REQUIRE(ops.SetFromJson(*entity, nlohmann::json{{"spotAngle", 45.0}, {"mode", "Off"}}).has_value());
    CHECK(entity->Get<TestLamp>().spot_angle == 45.0f);
    CHECK(entity->Get<TestLamp>().mode == TestMode::Off);
    CHECK(entity->Get<TestLamp>().count == 3);

    const auto failed = ops.SetFromJson(*entity, nlohmann::json{{"count", 100}, {"intensity", "x"}});
    REQUIRE_FALSE(failed.has_value());
    CHECK(entity->Get<TestLamp>().count == 3);
}

// 登録がリンクで消えないこと（/WHOLEARCHIVE:Scene.lib。D-PH-15）と、EntityGuid が runtimeOnly であること（手順 5）
TEST_CASE("EntityGuid in the Scene library is registered as runtimeOnly")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("EntityGuid");
    REQUIRE(info.has_value());
    CHECK(info->get().runtime_only);
    CHECK(info->get().fields.empty());

    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    const auto ops = SDEngine::Scene::ComponentRegistry::Get().Find("EntityGuid");
    REQUIRE(ops.has_value());
    CHECK(ops->get().Has(*entity));
    CHECK(ops->get().ToJson(*entity).is_object());
}

TEST_CASE("a type name that is not registered is not found")
{
    CHECK_FALSE(SDEngine::Scene::ComponentRegistry::Get().Find("NoSuchComponent").has_value());
}

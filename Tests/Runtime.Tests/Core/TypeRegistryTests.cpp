#include <ostream>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/TestComponents.h"

// 受け入れ条件 1: 型情報の列挙（FR-ECS-05）
TEST_CASE("registered components are enumerated with their fields, defaults and meta")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("TestLamp");
    REQUIRE(info.has_value());
    const SDEngine::ComponentTypeInfo& lamp = info->get();
    CHECK(lamp.category == "Test");
    CHECK(lamp.class_id == 114);
    CHECK(lamp.serialized_version == 1);
    CHECK_FALSE(lamp.runtime_only);
    REQUIRE(lamp.fields.size() == 4);
    CHECK(lamp.fields[3].name == "spotAngle");
    CHECK(lamp.fields[1].type == SDEngine::FieldType::Float);
    CHECK(lamp.fields[1].meta.min == 0.0f);
    CHECK(lamp.fields[1].meta.tooltip == "明るさ");
    CHECK(lamp.fields[1].meta.unit == "lux");
    CHECK(lamp.fields[1].default_value() == nlohmann::json(1.5f));
    CHECK(lamp.fields[2].visible_if.has_value());
}

TEST_CASE("an enum field names its enum, and the enum values are the declared values")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("TestLamp");
    REQUIRE(info.has_value());
    const SDEngine::FieldInfo& mode = info->get().fields[0];
    CHECK(mode.type == SDEngine::FieldType::Enum);
    CHECK(mode.enum_name == "TestMode");
    CHECK(mode.default_value() == "On");

    const auto enum_info = SDEngine::TypeRegistry::Get().FindEnum("TestMode");
    REQUIRE(enum_info.has_value());
    REQUIRE(enum_info->get().values.size() == 2);
    CHECK(enum_info->get().values[0].name == "Off");
    CHECK(enum_info->get().values[0].value == 0);
    CHECK(enum_info->get().values[1].name == "On");
    CHECK(enum_info->get().values[1].value == 1);
}

TEST_CASE("the visibleIf condition keeps the field and the value it compares")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("TestLamp");
    REQUIRE(info.has_value());
    const auto& condition = info->get().fields[2].visible_if;
    REQUIRE(condition.has_value());
    CHECK(condition->op == SDEngine::FieldCondition::Operator::Equal);
    CHECK(condition->field == "mode");
    CHECK(condition->GetValue() == "On");
}

TEST_CASE("a type that is not registered is not found, and components are listed by type name")
{
    CHECK_FALSE(SDEngine::TypeRegistry::Get().FindComponent("NoSuchComponent").has_value());
    CHECK_FALSE(SDEngine::TypeRegistry::Get().FindEnum("NoSuchEnum").has_value());

    const auto components = SDEngine::TypeRegistry::Get().GetComponents();
    CHECK(components.size() >= 1);
    for (uint32_t i = 1; i < static_cast<uint32_t>(components.size()); ++i)
    {
        CHECK(components[i - 1].type_name < components[i].type_name);
    }
}

TEST_CASE("a condition can be built from comparisons, and their and / or")
{
    using SDEngine::FieldCondition;
    const FieldCondition both = FieldCondition::And({FieldCondition::NotEquals("a", 1), FieldCondition::In("b", {"x", "y"})});
    CHECK(both.op == FieldCondition::Operator::And);
    REQUIRE(both.children.size() == 2);
    CHECK(both.children[0].op == FieldCondition::Operator::NotEqual);
    CHECK(both.children[1].op == FieldCondition::Operator::In);
    CHECK(both.children[1].GetValue() == nlohmann::json::array({"x", "y"}));
    CHECK(FieldCondition::Or({}).op == FieldCondition::Operator::Or);
}

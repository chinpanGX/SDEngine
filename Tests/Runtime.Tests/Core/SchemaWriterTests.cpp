#include <optional>
#include <ostream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/Hash64.h"
#include "Core/Reflection/Reflect.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Scene.h"
#include "Scene/TestComponents.h"

namespace
{
    std::optional<nlohmann::json> FindComponentByType(const nlohmann::json& schema, const std::string& type)
    {
        for (const nlohmann::json& component : schema["components"])
        {
            if (component["type"] == type)
            {
                return component;
            }
        }
        return std::nullopt;
    }

    const nlohmann::json& FieldByName(const nlohmann::json& component, const std::string& name)
    {
        for (const nlohmann::json& field : component["fields"])
        {
            if (field["name"] == name)
            {
                return field;
            }
        }
        FAIL("フィールドが無い: " << name);
        return component;
    }

    struct SchemaDoubleRow
    {
        double amount = 0.5;
    };
    SDENGINE_STRUCT(SchemaDoubleRow, SDENGINE_FIELD(amount))
}

// schema.json の内容。
TEST_CASE("schema.json lists the test component with its meta and condition")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    const auto lamp = FindComponentByType(schema, "TestLamp");
    REQUIRE(lamp.has_value());
    CHECK((*lamp)["category"] == "Test");
    CHECK((*lamp)["classId"] == 114);
    CHECK((*lamp)["serializedVersion"] == 1);
    CHECK(FieldByName(*lamp, "intensity")["meta"]["unit"] == "lux");
    CHECK(FieldByName(*lamp, "intensity")["meta"]["min"] == 0.0);
    CHECK(FieldByName(*lamp, "intensity")["meta"]["tooltip"] == "明るさ");
    CHECK(FieldByName(*lamp, "intensity")["ftype"] == "float");
    CHECK(FieldByName(*lamp, "count").contains("visibleIf"));
    CHECK(FieldByName(*lamp, "count")["visibleIf"]["op"] == "==");
    CHECK(FieldByName(*lamp, "count")["visibleIf"]["field"] == "mode");
    CHECK(FieldByName(*lamp, "count")["visibleIf"]["value"] == "On");
    CHECK_FALSE(FieldByName(*lamp, "mode").contains("visibleIf"));
    CHECK(FieldByName(*lamp, "mode")["ftype"] == "enum");
    CHECK(FieldByName(*lamp, "mode")["enum"] == "TestMode");
    CHECK(schema.contains("schemaHash"));
}

TEST_CASE("schema.json writes multiline only for the fields that set it")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    const auto text = FindComponentByType(schema, "Text");
    REQUIRE(text.has_value());
    CHECK(FieldByName(*text, "text")["meta"].value("multiline", false));
    CHECK_FALSE(FieldByName(*text, "color")["meta"].contains("multiline"));
}

TEST_CASE("schema.json writes the enums, and the reference kinds of reference fields")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    bool found_enum = false;
    for (const nlohmann::json& info : schema["enums"])
    {
        if (info["name"] == "TestMode")
        {
            found_enum = true;
            REQUIRE(info["values"].size() == 2);
            CHECK(info["values"][1]["name"] == "On");
            CHECK(info["values"][1]["value"] == 1);
        }
    }
    CHECK(found_enum);

    const auto pose = FindComponentByType(schema, "TestPose");
    REQUIRE(pose.has_value());
    CHECK(FieldByName(*pose, "texture")["ref"]["kind"] == "asset");
    CHECK(FieldByName(*pose, "texture")["ref"]["assetType"] == "Texture");
    CHECK(FieldByName(*pose, "target")["ref"]["kind"] == "entity");
}

TEST_CASE("runtimeOnly components are not written")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    CHECK_FALSE(FindComponentByType(schema, "EntityGuid").has_value());
}

TEST_CASE("the same registrations write the same bytes, and the hash comes first")
{
    const std::string first = SDEngine::WriteSchemaJson();
    CHECK(first == SDEngine::WriteSchemaJson());
    CHECK(first.starts_with("{\n  \"schemaHash\": \""));
    CHECK(first.ends_with("}\n"));
    CHECK(first.find('\r') == std::string::npos);
}

TEST_CASE("schemaHash is the Hash64 of the schema without the hash field")
{
    auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    const auto written = schema["schemaHash"].get<std::string>();
    CHECK(written.size() == 16);
    schema.erase("schemaHash");
    const std::string compact = schema.dump();
    CHECK(written == SDEngine::FormatHash(SDEngine::Hash64(SDEngine::Tests::AsBytes(compact))));
}

TEST_CASE("the schemaHash changes when the schema changes")
{
    const nlohmann::json document = nlohmann::json::parse(R"({"a": 1})");
    const nlohmann::json other = nlohmann::json::parse(R"({"a": 2})");
    CHECK(nlohmann::json::parse(SDEngine::WriteHashedJson(document, "schemaHash"))["schemaHash"] !=
          nlohmann::json::parse(SDEngine::WriteHashedJson(other, "schemaHash"))["schemaHash"]);
}

TEST_CASE("the default value in the schema equals the C++ initializer for every component")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    uint32_t checked = 0;
    for (const SDEngine::ComponentTypeInfo& component : SDEngine::TypeRegistry::Get().GetComponents())
    {
        if (component.runtime_only)
        {
            continue;
        }
        CAPTURE(component.type_name);
        CHECK_FALSE(component.category.empty()); // runtimeOnly でないコンポーネントは category が必須
        REQUIRE(component.default_to_json);
        const nlohmann::json constructed = component.default_to_json(); // T{} を JSON にしたもの
        const auto written = FindComponentByType(schema, component.type_name);
        REQUIRE(written.has_value());
        REQUIRE((*written)["fields"].size() == component.fields.size());
        for (const SDEngine::FieldInfo& field : component.fields)
        {
            CAPTURE(field.name);
            REQUIRE(constructed.contains(field.name));
            CHECK(constructed[field.name] == FieldByName(*written, field.name)["default"]);
            ++checked;
        }
    }
    CHECK(checked >= 12);
}

TEST_CASE("SchemaWriter: double has a name")
{
    const nlohmann::json written =
        SDEngine::StructInfoToSchemaJson(ReflectStructInfo(static_cast<const SchemaDoubleRow*>(nullptr)));
    CHECK(FieldByName(written, "amount")["ftype"] == "double");
    CHECK(FieldByName(written, "amount")["default"] == 0.5);
}

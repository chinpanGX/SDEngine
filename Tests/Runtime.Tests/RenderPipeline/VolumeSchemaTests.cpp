#include <optional>
#include <ostream>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/Assert.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideA.h"
#include "RenderPipeline/VolumeTestComponents.h"

namespace
{
    std::vector<std::string> recorded_failures;

    void RecordFailure(std::string_view message, const std::source_location& /*location*/)
    {
        recorded_failures.emplace_back(message);
    }

    // 失敗の処理を差し替えて、止まる登録が止まることを確かめる。差し替えた処理が、ほかのテストに残らないようにする。
    class ScopedAssertionHandler
    {
      public:
        ScopedAssertionHandler() : previous(SDEngine::SetAssertionHandler(RecordFailure))
        {
            recorded_failures.clear();
        }

        ~ScopedAssertionHandler()
        {
            SDEngine::SetAssertionHandler(this->previous);
        }

        ScopedAssertionHandler(const ScopedAssertionHandler&) = delete;
        ScopedAssertionHandler& operator=(const ScopedAssertionHandler&) = delete;

      private:
        SDEngine::AssertionHandler previous;
    };

    std::optional<nlohmann::json> FindByType(const nlohmann::json& list, const std::string& type)
    {
        for (const nlohmann::json& item : list)
        {
            if (item["type"] == type)
            {
                return item;
            }
        }
        return std::nullopt;
    }

    SDEngine::ComponentTypeInfo MakeInfo(std::string type_name, std::string category)
    {
        SDEngine::ComponentTypeInfo info;
        info.type_name = std::move(type_name);
        info.category = std::move(category);
        return info;
    }
}

// 補助: 型情報の節（D-VOL-14）
TEST_CASE("an override is registered apart from the components")
{
    const auto& registry = SDEngine::TypeRegistry::Get();
    CHECK(registry.FindVolumeOverride("TestVolumeAll").has_value());
    CHECK_FALSE(registry.FindComponent("TestVolumeAll").has_value());
    CHECK_FALSE(registry.FindVolumeOverride("TestLamp").has_value());
    for (const SDEngine::ComponentTypeInfo& component : registry.GetComponents())
    {
        CHECK(component.type_name != "TestVolumeAll");
        CHECK(component.type_name != "TestVolumeSecond");
    }
    const auto overrides = registry.GetVolumeOverrides();
    REQUIRE(overrides.size() >= 2);
    for (uint32_t i = 1; i < static_cast<uint32_t>(overrides.size()); ++i)
    {
        CHECK(overrides[i - 1].type_name < overrides[i].type_name);
    }
}

TEST_CASE("schema.json lists the overrides in volumeOverrides with the shape of components, and not in components")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    REQUIRE(schema.contains("volumeOverrides"));
    REQUIRE(schema["volumeOverrides"].is_array());
    CHECK_FALSE(FindByType(schema["components"], "TestVolumeAll").has_value());
    CHECK_FALSE(FindByType(schema["components"], "TestVolumeSecond").has_value());

    const auto all = FindByType(schema["volumeOverrides"], "TestVolumeAll");
    REQUIRE(all.has_value());
    CHECK((*all)["category"] == "Post-processing");
    CHECK((*all)["classId"] == 114);
    CHECK((*all)["serializedVersion"] == 1);
    CHECK((*all)["formerNames"].is_array());
    REQUIRE((*all)["fields"].size() == 9);

    const nlohmann::json& clamped = (*all)["fields"][1];
    CHECK(clamped["name"] == "clampedValue");
    CHECK(clamped["ftype"] == "float");
    CHECK(clamped["meta"]["range"] == nlohmann::json::array({0.0, 2.0}));
    CHECK(clamped["default"] == nlohmann::json{{"override", false}, {"value", 0.5}});
    CHECK((*all)["fields"][2]["meta"]["min"] == 1.0);
    CHECK((*all)["fields"][3]["ftype"] == "color");
    CHECK((*all)["fields"][3]["meta"]["hdr"] == true);
    CHECK((*all)["fields"][3]["meta"]["showAlpha"] == true);
    CHECK((*all)["fields"][5]["ftype"] == "enum");
    CHECK((*all)["fields"][5]["enum"] == "TestVolumeQuality");
    CHECK((*all)["fields"][6]["ftype"] == "ref");
    CHECK((*all)["fields"][6]["ref"]["assetType"] == "Texture");
    CHECK((*all)["fields"][7]["ftype"] == "curve");
    CHECK((*all)["fields"][8]["ftype"] == "vec2");

    // オーバーライドが使う enum は enums に出る。
    bool found_enum = false;
    for (const nlohmann::json& info : schema["enums"])
    {
        found_enum = found_enum || info["name"] == "TestVolumeQuality";
    }
    CHECK(found_enum);
    // active はフィールドにしない（Profile のファイルの m_Active）。
    for (const nlohmann::json& field : (*all)["fields"])
    {
        CHECK(field["name"] != "active");
    }
}

TEST_CASE("the schema hash covers the overrides")
{
    const nlohmann::json components_only = nlohmann::json::parse(R"({"components": [], "volumeOverrides": []})");
    const nlohmann::json with_override =
        nlohmann::json::parse(R"({"components": [], "volumeOverrides": [{"type": "A"}]})");
    CHECK(nlohmann::json::parse(SDEngine::WriteHashedJson(components_only, "schemaHash"))["schemaHash"] !=
          nlohmann::json::parse(SDEngine::WriteHashedJson(with_override, "schemaHash"))["schemaHash"]);
}

TEST_CASE("an override with a category outside the four is stopped, and is not registered")
{
    ScopedAssertionHandler handler;
    SDEngine::TypeRegistry::Get().RegisterVolumeOverride(MakeInfo("BadCategoryOverride", "Misc"));
    REQUIRE(recorded_failures.size() == 1);
    CHECK_FALSE(SDEngine::TypeRegistry::Get().FindVolumeOverride("BadCategoryOverride").has_value());
}

TEST_CASE("each of the four categories is accepted")
{
    ScopedAssertionHandler handler;
    for (const char* category : {"Post-processing", "Lighting", "Sky", "Exposure"})
    {
        const std::string name = std::string("CategoryCheck") + category;
        SDEngine::TypeRegistry::Get().RegisterVolumeOverride(MakeInfo(name, category));
        CHECK(SDEngine::TypeRegistry::Get().FindVolumeOverride(name).has_value());
    }
    CHECK(recorded_failures.empty());
}

TEST_CASE("an override with the name of a component or of another override is stopped")
{
    ScopedAssertionHandler handler;
    SDEngine::TypeRegistry::Get().RegisterVolumeOverride(MakeInfo("TestLamp", "Lighting"));
    REQUIRE(recorded_failures.size() == 1);
    CHECK_FALSE(SDEngine::TypeRegistry::Get().FindVolumeOverride("TestLamp").has_value());

    recorded_failures.clear();
    SDEngine::TypeRegistry::Get().RegisterVolumeOverride(MakeInfo("TestVolumeAll", "Lighting"));
    CHECK(recorded_failures.size() == 1);
    CHECK(SDEngine::TypeRegistry::Get().FindVolumeOverride("TestVolumeAll")->get().category == "Post-processing");
}

TEST_CASE("a component with the name of an override is stopped")
{
    ScopedAssertionHandler handler;
    SDEngine::TypeRegistry::Get().RegisterComponent(MakeInfo("TestVolumeSecond", "Test"));
    REQUIRE(recorded_failures.size() == 1);
    CHECK_FALSE(SDEngine::TypeRegistry::Get().FindComponent("TestVolumeSecond").has_value());
}

// FR-INS-06: Inspector の Volume の確認に使う、本体側のダミーのオーバーライド（D-PH-17、D-PH-15）
TEST_CASE("DummyOverrideA is an override of Post-processing with its parameters in order, and not a component")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    CHECK_FALSE(FindByType(schema["components"], "DummyOverrideA").has_value());

    const auto dummy = FindByType(schema["volumeOverrides"], "DummyOverrideA");
    REQUIRE(dummy.has_value());
    CHECK((*dummy)["category"] == "Post-processing");
    REQUIRE((*dummy)["fields"].size() == 5);
    CHECK((*dummy)["fields"][0]["name"] == "strength");
    CHECK((*dummy)["fields"][0]["ftype"] == "float");
    CHECK((*dummy)["fields"][0]["default"] == nlohmann::json{{"override", false}, {"value", 1.0}});
    CHECK((*dummy)["fields"][1]["name"] == "flag");
    CHECK((*dummy)["fields"][1]["ftype"] == "bool");
    CHECK((*dummy)["fields"][1]["default"] == nlohmann::json{{"override", false}, {"value", false}});
    CHECK((*dummy)["fields"][2]["name"] == "amount");
    CHECK((*dummy)["fields"][2]["meta"]["range"] == nlohmann::json::array({0.0, 1.0}));
    CHECK((*dummy)["fields"][3]["name"] == "floorValue");
    CHECK((*dummy)["fields"][3]["meta"]["min"] == 0.0);
    CHECK((*dummy)["fields"][4]["name"] == "tint");
    CHECK((*dummy)["fields"][4]["ftype"] == "color");
}

TEST_CASE("DummyOverrideA is registered in the volume component registry and is created with its defaults")
{
    const auto& registry = SDEngine::RenderPipeline::VolumeComponentRegistry::Get();
    const auto info = registry.Find("DummyOverrideA");
    REQUIRE(info.has_value());
    CHECK(info->get().category == "Post-processing");
    CHECK(info->get().parameter_accessors.size() == 5);

    const auto created = registry.Create(info->get());
    const auto* dummy = dynamic_cast<const SDEngine::RenderPipeline::DummyOverrideA*>(created.get());
    REQUIRE(dummy != nullptr);
    CHECK(dummy->strength.value == 1.0f);
    CHECK_FALSE(dummy->strength.override_state);
    CHECK_FALSE(dummy->flag.value);
    CHECK_FALSE(dummy->flag.override_state);
    CHECK(dummy->active);
}

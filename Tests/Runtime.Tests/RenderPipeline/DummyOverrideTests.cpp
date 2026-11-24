#include <set>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/Reflection/SchemaWriter.h"
#include "Core/Reflection/TypeRegistry.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideA.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideB.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

// FR-VOL-03: テスト用のダミーのオーバーライド（DummyOverrideA、DummyOverrideB）。
namespace
{
    using SDEngine::RenderPipeline::VolumeComponentRegistry;

    // パラメータの種類の名前（D-VOL-02 の 10 型）を、パラメータの実体から求める。
    std::string KindOf(const SDEngine::RenderPipeline::VolumeParameterBase& parameter, const nlohmann::json& field)
    {
        using namespace SDEngine::RenderPipeline;
        if (dynamic_cast<const ClampedFloatParameter*>(&parameter) != nullptr)
        {
            return "ClampedFloat";
        }
        if (dynamic_cast<const MinFloatParameter*>(&parameter) != nullptr)
        {
            return "MinFloat";
        }
        if (dynamic_cast<const FloatParameter*>(&parameter) != nullptr)
        {
            return "Float";
        }
        if (dynamic_cast<const ColorParameter*>(&parameter) != nullptr)
        {
            return "Color";
        }
        if (dynamic_cast<const BoolParameter*>(&parameter) != nullptr)
        {
            return "Bool";
        }
        if (dynamic_cast<const TextureParameter*>(&parameter) != nullptr)
        {
            return "Texture";
        }
        if (dynamic_cast<const CurveParameter*>(&parameter) != nullptr)
        {
            return "Curve";
        }
        if (dynamic_cast<const Vector2Parameter*>(&parameter) != nullptr)
        {
            return "Vector2";
        }
        if (dynamic_cast<const Vector4Parameter*>(&parameter) != nullptr)
        {
            return "Vector4";
        }
        // EnumParameter<E> は E ごとの型なので、型情報の ftype で見分ける。
        return field["ftype"] == "enum" ? "Enum" : "Unknown";
    }

    std::set<std::string> KindsOf(const char* type_name, const nlohmann::json& schema)
    {
        const auto& registry = VolumeComponentRegistry::Get();
        const auto info = registry.Find(type_name);
        REQUIRE(info.has_value());
        auto component = registry.Create(info->get());
        nlohmann::json fields;
        for (const nlohmann::json& entry : schema["volumeOverrides"])
        {
            if (entry["type"] == type_name)
            {
                fields = entry["fields"];
            }
        }
        REQUIRE(fields.size() == info->get().parameter_accessors.size());
        std::set<std::string> kinds;
        for (size_t i = 0; i < info->get().parameter_accessors.size(); ++i)
        {
            kinds.insert(KindOf(*info->get().parameter_accessors[i](*component), fields[i]));
        }
        return kinds;
    }
}

TEST_CASE(
    "DummyOverrideA and DummyOverrideB are both in the self-registered list and in volumeOverrides, not in components")
{
    const auto& types = SDEngine::TypeRegistry::Get();
    CHECK(types.FindVolumeOverride("DummyOverrideA").has_value());
    CHECK(types.FindVolumeOverride("DummyOverrideB").has_value());
    CHECK(VolumeComponentRegistry::Get().Find("DummyOverrideA").has_value());
    CHECK(VolumeComponentRegistry::Get().Find("DummyOverrideB").has_value());

    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    for (const char* name : {"DummyOverrideA", "DummyOverrideB"})
    {
        bool in_overrides = false;
        for (const nlohmann::json& entry : schema["volumeOverrides"])
        {
            if (entry["type"] == name)
            {
                in_overrides = true;
                CHECK(entry["category"] == "Post-processing");
            }
        }
        CHECK(in_overrides);
        for (const nlohmann::json& entry : schema["components"])
        {
            CHECK(entry["type"] != name);
        }
    }
}

TEST_CASE("the two dummy overrides together have all ten parameter types of D-VOL-02")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    std::set<std::string> kinds = KindsOf("DummyOverrideA", schema);
    const std::set<std::string> kinds_b = KindsOf("DummyOverrideB", schema);
    kinds.insert(kinds_b.begin(), kinds_b.end());
    const std::set<std::string> expected{"Float", "ClampedFloat", "MinFloat", "Color",   "Bool",
                                         "Enum",  "Texture",      "Curve",    "Vector2", "Vector4"};
    CHECK(kinds == expected);
}

TEST_CASE("DummyOverrideB is created with its defaults, and the enum is listed in enums")
{
    const auto info = VolumeComponentRegistry::Get().Find("DummyOverrideB");
    REQUIRE(info.has_value());
    const auto created = VolumeComponentRegistry::Get().Create(info->get());
    const auto* dummy = dynamic_cast<const SDEngine::RenderPipeline::DummyOverrideB*>(created.get());
    REQUIRE(dummy != nullptr);
    CHECK(dummy->mode.value == SDEngine::RenderPipeline::DummyBlendMode::Multiply);
    CHECK(dummy->mask.value == SDEngine::AssetRef{});
    CHECK(dummy->center.value.x == 0.5f);
    CHECK(dummy->center.value.y == 0.5f);
    CHECK(dummy->tint.value.x == 1.0f);
    CHECK(dummy->tint.value.w == 0.25f);
    CHECK_FALSE(dummy->mode.override_state);
    CHECK(dummy->active);

    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    bool found_enum = false;
    for (const nlohmann::json& entry : schema["enums"])
    {
        found_enum = found_enum || entry["name"] == "DummyBlendMode";
    }
    CHECK(found_enum);
}

#include <fstream>
#include <optional>
#include <sstream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/ComponentYaml.h"
#include "Common/TestData.h"
#include "Core/Gradient.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/TestComponents.h"
#include "Scene/WorldSwap.h"

using namespace SDEngine;

namespace
{
    // C# の SampleScenes.ParticleValues が書いたシーン。値は、そちらと同じものを前提にする。
    std::string ReadSample()
    {
        std::ifstream stream(SDEngine::Tests::TestDataPath("Particles/minmax_component.scene"), std::ios::binary);
        REQUIRE(stream);
        std::ostringstream text;
        text << stream.rdbuf();
        return text.str();
    }

    const ComponentTypeInfo& Info()
    {
        const auto info = TypeRegistry::Get().FindComponent("TestParticleValues");
        REQUIRE(info);
        return info->get();
    }

    // 最初のエンティティ（Values）の、項目の行を置き換える。value が無ければ、行ごと消す。
    std::string ReplaceLine(std::string text, std::string_view key, std::optional<std::string_view> value)
    {
        const std::string needle = std::format("\n  {}: ", key);
        const size_t begin = text.find(needle);
        REQUIRE(begin != std::string::npos);
        const size_t end = text.find('\n', begin + 1);
        text.replace(begin, end - begin, value ? std::format("\n  {}: {}", key, *value) : std::string());
        return text;
    }

    // 最初のエンティティ（Values）の、コンポーネントの項目の行。字下げは外す。
    std::string SampleFields(const std::string& text)
    {
        const std::string_view marker = "m_TypeName: \"TestParticleValues\"\n";
        const size_t begin = text.find(marker) + marker.size();
        const size_t end = text.find("--- ", begin);
        std::string fields;
        for (size_t line = begin; line < end;)
        {
            const size_t next = text.find('\n', line) + 1;
            fields += text.substr(line + 2, next - line - 2);
            line = next;
        }
        return fields;
    }

    TestParticleValues LoadValues(const std::string& text, const char* guid)
    {
        const auto scene = Scene::RebuildFromSceneYaml(text);
        REQUIRE(scene.has_value());
        const auto entity = (*scene)->FindEntity(*Guid::Parse(guid));
        REQUIRE(entity);
        return entity->Get<TestParticleValues>();
    }

    constexpr const char* VALUES_GUID = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c301";
    constexpr const char* DEFAULTS_GUID = "c3c3c3c3c3c3c3c3c3c3c3c3c3c3c302";

    float Ticks(uint32_t ticks)
    {
        return GradientTimeFromTicks(ticks);
    }
}

TEST_CASE("ComponentYamlValues: a scene written by C# is read")
{
    const std::string text = ReadSample();
    const TestParticleValues values = LoadValues(text, VALUES_GUID);

    CHECK(values.fade == Curve{{{0.0f, 0.25f, 0.0f, 1.0f}, {0.5f, 1.0f, 1.0f, -1.0f}, {1.0f, 0.0f, 0.0f, 0.0f}}, 4, 8});
    CHECK(values.ramp == Gradient{GradientMode::Fixed,
                                  {{Ticks(0), {1.0f, 0.0f, 0.0f, 1.0f}},
                                   {Ticks(16384), {0.0f, 0.5f, 0.0f, 1.0f}},
                                   {Ticks(65535), {0.0f, 0.0f, 2.0f, 1.0f}}},
                                  {{Ticks(0), 0.5f}}});
    CHECK(values.amount == MinMaxCurve{MinMaxCurveMode::TwoCurves, 4.0f, 1.0f,
                                       Curve{{{0.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}, 2, 2},
                                       Curve{{{0.0f, 1.0f, 0.0f, 0.0f}}, 2, 2}});

    MinMaxGradient tint;
    tint.min_max_state = MinMaxGradientMode::TwoGradients;
    tint.max_color = Color{0.25f, 0.5f, 0.75f, 0.5f};
    tint.min_color = Color{1.0f, 0.0f, 0.0f, 1.0f};
    tint.max_gradient = Gradient{GradientMode::Blend,
                                 {{Ticks(0), {1.0f, 1.0f, 1.0f, 1.0f}}, {Ticks(65535), {1.0f, 0.0f, 0.0f, 1.0f}}},
                                 {{Ticks(0), 1.0f}, {Ticks(65535), 0.0f}}};
    tint.min_gradient.mode = GradientMode::Fixed;
    for (uint32_t i = 0; i < GRADIENT_MAX_KEYS; ++i)
    {
        const float time = Ticks(GradientTimeToTicks(static_cast<float>(i) / 7.0f));
        tint.min_gradient.color_keys.push_back({time, {static_cast<float>(i) / 8.0f, 0.0f, 0.0f, 1.0f}});
    }
    tint.min_gradient.alpha_keys = {{Ticks(0), 1.0f}, {Ticks(32768), 0.25f}, {Ticks(65535), 0.0f}};
    CHECK(values.tint == tint);

    REQUIRE(values.amounts.size() == 2);
    CHECK(values.amounts[0] == MinMaxCurve{MinMaxCurveMode::Constant, 30.0f});
    CHECK(values.amounts[1] == MinMaxCurve{MinMaxCurveMode::TwoConstants, 3.0f, 1.0f});

    const TestParticleValues defaults = LoadValues(text, DEFAULTS_GUID);
    CHECK(defaults.fade == Curve{});
    CHECK(defaults.ramp == Gradient{});
    CHECK(defaults.amount == MinMaxCurve{.scalar = 5.0f});
    CHECK(defaults.tint == MinMaxGradient{});
    CHECK(defaults.amounts.empty());
}

TEST_CASE("ComponentYamlValues: round trip")
{
    const std::string fields = SampleFields(ReadSample());
    const auto json = Asset::ReadComponentYaml(Info(), fields, {});
    REQUIRE(json);
    const auto written = Asset::WriteComponentYaml(Info(), *json, {});
    REQUIRE(written);
    // 使わない点も含めて、C# が書いた文字列と同じ。
    CHECK(*written == fields);
    const auto again = Asset::ReadComponentYaml(Info(), *written, {});
    REQUIRE(again);
    CHECK(*again == *json);
}

TEST_CASE("ComponentYamlValues: missing fields use the struct default")
{
    const std::string text = ReadSample();
    const TestParticleValues partial =
        LoadValues(ReplaceLine(text, "m_Amount", "{minMaxState: 3, minScalar: 2}"), VALUES_GUID);
    CHECK(partial.amount.min_max_state == MinMaxCurveMode::TwoConstants);
    CHECK(partial.amount.min_scalar == 2.0f);
    // コンポーネントの既定値の 5 ではなく、構造体の既定値の 0。
    CHECK(partial.amount.scalar == 0.0f);
    CHECK(partial.amount.max_curve.keys.empty());
    CHECK(partial.amount.min_curve.keys.empty());

    const TestParticleValues absent = LoadValues(ReplaceLine(text, "m_Amount", std::nullopt), VALUES_GUID);
    CHECK(absent.amount.scalar == 5.0f);
}

TEST_CASE("ComponentYamlValues: unknown fields are refused")
{
    const auto in_struct = Asset::ReadComponentYaml(Info(), "m_Amount: {minMaxState: 3, foo: 1}\n", {});
    REQUIRE_FALSE(in_struct);
    CHECK(in_struct.error() == FieldError::UnknownField);

    const auto in_curve = Asset::ReadComponentYaml(Info(), "m_Fade: {m_Curve: [], foo: 1}\n", {});
    REQUIRE_FALSE(in_curve);
    CHECK(in_curve.error() == FieldError::BadValue);
}

// C# の SceneYamlValuesTests も同じファイルを読む。
TEST_CASE("ComponentYamlValues: bad gradients are refused")
{
    std::ifstream stream(SDEngine::Tests::TestDataPath("Particles/gradient_invalid.json"), std::ios::binary);
    REQUIRE(stream);
    const auto root = nlohmann::json::parse(stream);
    REQUIRE(root.at("gradients").size() == 13);
    for (const auto& entry : root.at("gradients"))
    {
        CAPTURE(entry.at("name").get<std::string>());
        const auto result =
            Asset::ReadComponentYaml(Info(), std::format("m_Ramp: {}\n", entry.at("yaml").get<std::string>()), {});
        REQUIRE_FALSE(result);
        CHECK(result.error() == FieldError::BadValue);
    }

    // 同じ時間の点、点の数 0、点の数 8 は読める。
    Gradient eight{GradientMode::Fixed, {}, {}};
    for (uint32_t i = 0; i < GRADIENT_MAX_KEYS; ++i)
    {
        eight.color_keys.push_back({Ticks(32768), {static_cast<float>(i) / 8.0f, 0.0f, 0.0f, 1.0f}});
    }
    const Gradient same{GradientMode::Blend,
                        {{Ticks(32768), {1.0f, 0.0f, 0.0f, 1.0f}}, {Ticks(32768), {0.0f, 1.0f, 0.0f, 1.0f}}},
                        {{Ticks(32768), 1.0f}, {Ticks(32768), 0.0f}}};
    for (const Gradient& gradient : {same, Gradient{}, eight})
    {
        const auto written = Asset::WriteComponentYaml(Info(), {{"ramp", FieldToJson(gradient)}}, {});
        REQUIRE(written);
        const auto read = Asset::ReadComponentYaml(Info(), *written, {});
        REQUIRE(read);
        Gradient back;
        REQUIRE(FieldFromJson(read->at("ramp"), back));
        CHECK(back == gradient);
    }
}

#include <cmath>
#include <fstream>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestData.h"
#include "Common/Tolerances.h"
#include "Core/Gradient.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/SrgbConversion.h"

using namespace SDEngine;

namespace
{
    constexpr Color RED{1.0f, 0.0f, 0.0f, 1.0f};
    constexpr Color GREEN{0.0f, 1.0f, 0.0f, 1.0f};
    constexpr Color BLUE{0.0f, 0.0f, 1.0f, 1.0f};
    constexpr Color WHITE{1.0f, 1.0f, 1.0f, 1.0f};

    // 画面に出る 0〜255 の値。
    int ToByte(float srgb)
    {
        return static_cast<int>(std::lround(srgb * 255.0f));
    }

    // 赤、緑、青と、不透明度を、時間と合わせて比べる。色の点の a は使わないので、比べない。
    void CheckExact(const Gradient& gradient, float time, const Color& rgb, float alpha)
    {
        CAPTURE(time);
        const Color color = EvaluateGradient(gradient, time);
        CHECK(color.r == rgb.r);
        CHECK(color.g == rgb.g);
        CHECK(color.b == rgb.b);
        CHECK(color.a == alpha);
    }
}

TEST_CASE("Gradient: halfway from white to red")
{
    const Gradient gradient{GradientMode::Blend, {{0.0f, WHITE}, {1.0f, RED}}, {{0.0f, 1.0f}, {1.0f, 0.0f}}};
    const Color color = EvaluateGradient(gradient, 0.5f);
    CHECK(ToByte(LinearToSrgb(color.r)) == 255);
    CHECK(std::abs(ToByte(LinearToSrgb(color.g)) - 127) <= 1);
    CHECK(std::abs(ToByte(LinearToSrgb(color.b)) - 127) <= 1);
    CHECK(std::abs(ToByte(color.a) - 127) <= 1);
}

TEST_CASE("Gradient: outside the keys and one key")
{
    const Gradient two{GradientMode::Blend, {{0.2f, RED}, {0.8f, BLUE}}, {{0.2f, 1.0f}, {0.8f, 0.0f}}};
    CheckExact(two, 0.0f, RED, 1.0f);
    CheckExact(two, 1.0f, BLUE, 0.0f);

    const Gradient one{GradientMode::Blend, {{0.5f, GREEN}}, {{0.5f, 0.25f}}};
    for (const float time : {0.0f, 0.5f, 1.0f})
    {
        CheckExact(one, time, GREEN, 0.25f);
    }

    CheckExact(Gradient{}, 0.3f, WHITE, 1.0f);
}

TEST_CASE("Gradient: fixed does not blend")
{
    // 点の間は、後ろの点の値になる。点の上は、その点の値。
    const Gradient three{GradientMode::Fixed, {{0.0f, RED}, {0.5f, GREEN}, {1.0f, BLUE}}, {{0.0f, 1.0f}, {1.0f, 0.0f}}};
    CheckExact(three, 0.0f, RED, 1.0f);
    for (const float time : {0.1f, 0.4f, 0.5f})
    {
        CheckExact(three, time, GREEN, 0.0f);
    }
    for (const float time : {0.6f, 0.9f, 1.0f})
    {
        CheckExact(three, time, BLUE, 0.0f);
    }

    const Gradient inner{GradientMode::Fixed, {{0.2f, RED}, {0.8f, BLUE}}, {{0.2f, 1.0f}, {0.8f, 0.0f}}};
    CheckExact(inner, 0.0f, RED, 1.0f);
    CheckExact(inner, 1.0f, BLUE, 0.0f);

    // 同じ時間の点。その時間では、組の最初の点の値になる。最後の時間でも同じ。
    const Gradient same{GradientMode::Fixed,
                        {{0.2f, RED}, {0.2f, GREEN}, {0.4f, BLUE}, {0.4f, RED}, {0.8f, GREEN}, {0.8f, BLUE}},
                        {{0.2f, 1.0f}, {0.2f, 0.0f}, {0.4f, 1.0f}, {0.4f, 0.0f}, {0.8f, 1.0f}, {0.8f, 0.0f}}};
    CheckExact(same, 0.0f, RED, 1.0f);
    CheckExact(same, 0.2f, RED, 1.0f);
    CheckExact(same, 0.3f, BLUE, 1.0f);
    CheckExact(same, 0.4f, BLUE, 1.0f);
    CheckExact(same, 0.6f, GREEN, 1.0f);
    CheckExact(same, 0.8f, GREEN, 1.0f);
    CheckExact(same, 1.0f, GREEN, 1.0f);
}

// C# の GradientData と同じ見本を読む。
TEST_CASE("Gradient: samples match")
{
    std::ifstream stream(SDEngine::Tests::TestDataPath("Particles/gradient_samples.json"), std::ios::binary);
    REQUIRE(stream);
    const auto root = nlohmann::json::parse(stream);
    const double tolerance = SDEngine::Tests::GetTolerance(root.at("tolerance").get<std::string>());
    uint32_t count = 0;
    for (const auto& entry : root.at("gradients"))
    {
        Gradient gradient;
        REQUIRE(FieldFromJson(entry, gradient));
        for (const auto& sample : entry.at("samples"))
        {
            CAPTURE(entry.at("name").get<std::string>());
            CAPTURE(sample.at("time").get<double>());
            const Color color = EvaluateGradient(gradient, sample.at("time").get<float>());
            const auto& expected = sample.at("color");
            CHECK(color.r == doctest::Approx(expected[0].get<double>()).epsilon(tolerance));
            CHECK(color.g == doctest::Approx(expected[1].get<double>()).epsilon(tolerance));
            CHECK(color.b == doctest::Approx(expected[2].get<double>()).epsilon(tolerance));
            CHECK(color.a == doctest::Approx(expected[3].get<double>()).epsilon(tolerance));
            ++count;
        }
    }
    CHECK(count > 0);
}

TEST_CASE("Gradient: bad json is refused")
{
    const nlohmann::json good = {
        {"mode", "Blend"},
        {"colorKeys", {{{"time", 0.25}, {"color", {1, 0, 0}}}, {{"time", 0.5}, {"color", {0, 1, 0}}}}},
        {"alphaKeys", {{{"time", 0.0}, {"alpha", 1}}}}};
    Gradient out;
    REQUIRE(FieldFromJson(good, out));
    CHECK(out.color_keys.size() == 2);
    // JSON に無い color.a は 1。
    CHECK(out.color_keys[0].color == Color{1.0f, 0.0f, 0.0f, 1.0f});

    const auto refused = [&](const nlohmann::json& json) {
        Gradient value = out;
        const auto result = FieldFromJson(json, value);
        // 断ったときは、out を変えない。
        return !result && result.error() == FieldError::BadValue && value == out;
    };

    nlohmann::json nine = good;
    for (int i = 0; i < 7; ++i)
    {
        nine["colorKeys"].push_back({{"time", 0.5}, {"color", {0, 0, 0}}});
    }
    REQUIRE(nine["colorKeys"].size() == 9);
    CHECK(refused(nine));

    nlohmann::json outside = good;
    outside["colorKeys"][1]["time"] = 1.5;
    CHECK(refused(outside));

    nlohmann::json backwards = good;
    backwards["colorKeys"][1]["time"] = 0.125;
    CHECK(refused(backwards));

    nlohmann::json mode = good;
    mode["mode"] = "Other";
    CHECK(refused(mode));

    nlohmann::json missing = good;
    missing.erase("alphaKeys");
    CHECK(refused(missing));

    // 同じ時間の点と、点の数 8 は受ける。
    nlohmann::json eight = good;
    for (int i = 0; i < 6; ++i)
    {
        eight["colorKeys"].push_back({{"time", 0.5}, {"color", {0, 0, 0}}});
    }
    Gradient full;
    CHECK(FieldFromJson(eight, full));
    CHECK(full.color_keys.size() == GRADIENT_MAX_KEYS);
}

TEST_CASE("Gradient: time ticks")
{
    CHECK(GradientTimeToTicks(0.0f) == 0);
    CHECK(GradientTimeToTicks(0.25f) == 16384);
    CHECK(GradientTimeToTicks(0.33f) == 21627);
    CHECK(GradientTimeToTicks(0.5f) == 32768);
    CHECK(GradientTimeToTicks(1.0f) == 65535);

    uint32_t mismatches = 0;
    for (uint32_t ticks = 0; ticks <= 65535; ++ticks)
    {
        if (GradientTimeToTicks(GradientTimeFromTicks(ticks)) != ticks)
        {
            ++mismatches;
        }
    }
    CHECK(mismatches == 0);
}

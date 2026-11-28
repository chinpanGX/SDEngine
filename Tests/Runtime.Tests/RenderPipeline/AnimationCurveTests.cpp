#include <cmath>
#include <fstream>
#include <limits>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestData.h"
#include "Common/Tolerances.h"
#include "RenderPipeline/Volume/AnimationCurve.h"

using namespace SDEngine;
using namespace SDEngine::RenderPipeline;

namespace
{
    // Unity と同じエルミート補間（キー間の時間を 0 から 1 にして、傾きは区間の長さ倍する）。
    float HermiteReference(float t0, float v0, float out0, float t1, float v1, float in1, float time)
    {
        const float dt = t1 - t0;
        const float s = (time - t0) / dt;
        const float s2 = s * s;
        const float s3 = s2 * s;
        return (2 * s3 - 3 * s2 + 1) * v0 + (s3 - 2 * s2 + s) * out0 * dt + (-2 * s3 + 3 * s2) * v1 +
               (s3 - s2) * in1 * dt;
    }
}

TEST_CASE("AnimationCurve evaluates keys, Hermite segments and wrap modes like Unity")
{
    const AnimationCurve curve({{0.0f, 0.0f, 0.0f, 2.0f}, {1.0f, 1.0f, 0.0f, 0.0f}}, CurveWrapMode::Loop,
                               CurveWrapMode::Loop);
    CHECK(curve.Evaluate(0.0f) == doctest::Approx(0.0f));
    CHECK(curve.Evaluate(1.0f) == doctest::Approx(1.0f));
    CHECK(curve.Evaluate(0.5f) == doctest::Approx(HermiteReference(0.0f, 0.0f, 2.0f, 1.0f, 1.0f, 0.0f, 0.5f)));
    CHECK(curve.Evaluate(0.25f) == doctest::Approx(HermiteReference(0.0f, 0.0f, 2.0f, 1.0f, 1.0f, 0.0f, 0.25f)));
    CHECK(curve.Evaluate(1.25f) == doctest::Approx(curve.Evaluate(0.25f)));
    CHECK(curve.Evaluate(-0.75f) == doctest::Approx(curve.Evaluate(0.25f)));
}

TEST_CASE("AnimationCurve clamps outside the keys by default and ping-pongs when asked")
{
    const AnimationCurve clamp({{0.0f, 1.0f, 0.0f, 0.0f}, {2.0f, 3.0f, 0.0f, 0.0f}});
    CHECK(clamp.Evaluate(-5.0f) == doctest::Approx(1.0f));
    CHECK(clamp.Evaluate(9.0f) == doctest::Approx(3.0f));

    const AnimationCurve ping({{0.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}, CurveWrapMode::PingPong,
                              CurveWrapMode::PingPong);
    CHECK(ping.Evaluate(1.25f) == doctest::Approx(ping.Evaluate(0.75f)));
    CHECK(ping.Evaluate(2.25f) == doctest::Approx(ping.Evaluate(0.25f)));
    CHECK(ping.Evaluate(-0.25f) == doctest::Approx(ping.Evaluate(0.25f)));
}

TEST_CASE("AnimationCurve with no key returns 0, one key returns its value, a linear segment is linear")
{
    CHECK(AnimationCurve{}.Evaluate(0.3f) == 0.0f);
    CHECK(AnimationCurve({{0.5f, 0.7f, 0.0f, 0.0f}}).Evaluate(100.0f) == doctest::Approx(0.7f));
    const AnimationCurve line({{0.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}});
    CHECK(line.Evaluate(0.3f) == doctest::Approx(0.3f));
}

TEST_CASE("AnimationCurve holds the value for an infinite tangent (step)")
{
    const float inf = std::numeric_limits<float>::infinity();
    const AnimationCurve step({{0.0f, 0.0f, 0.0f, inf}, {1.0f, 1.0f, inf, 0.0f}});
    CHECK(step.Evaluate(0.5f) == doctest::Approx(0.0f));
    CHECK(step.Evaluate(1.0f) == doctest::Approx(1.0f));
}

TEST_CASE("wrap mode and the file integer map both ways, and the Curve of Core is used as is")
{
    for (const CurveWrapMode mode : {CurveWrapMode::Clamp, CurveWrapMode::Loop, CurveWrapMode::PingPong})
    {
        CHECK(WrapModeFromInfinity(InfinityFromWrapMode(mode)) == mode);
    }
    CHECK(WrapModeFromInfinity(2) == CurveWrapMode::Clamp);
    const AnimationCurve from_file(Curve{{{0.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}, 2, 2});
    CHECK(from_file.Evaluate(0.5f) == doctest::Approx(0.5f));
}

// C# の AnimationCurveData と同じ見本を読む（D-TST-09）。
TEST_CASE("AnimationCurve matches the shared curve_samples.json")
{
    std::ifstream stream(SDEngine::Tests::TestDataPath("Volume/curve_samples.json"), std::ios::binary);
    REQUIRE(stream);
    const auto root = nlohmann::json::parse(stream);
    const double tolerance = SDEngine::Tests::GetTolerance(root.at("tolerance").get<std::string>());
    for (const auto& entry : root.at("curves"))
    {
        Curve curve;
        for (const auto& key : entry.at("keys"))
        {
            curve.keys.push_back({key.at("time").get<float>(), key.at("value").get<float>(),
                                  key.at("inSlope").get<float>(), key.at("outSlope").get<float>()});
        }
        curve.pre_infinity = entry.at("preInfinity").get<int32_t>();
        curve.post_infinity = entry.at("postInfinity").get<int32_t>();
        const AnimationCurve animation(curve);
        for (const auto& sample : entry.at("samples"))
        {
            CAPTURE(entry.at("name").get<std::string>());
            CAPTURE(sample.at("time").get<double>());
            CHECK(animation.Evaluate(sample.at("time").get<float>()) ==
                  doctest::Approx(sample.at("value").get<double>()).epsilon(tolerance));
        }
    }
}

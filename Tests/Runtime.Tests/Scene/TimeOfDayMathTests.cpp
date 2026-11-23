#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include <doctest/doctest.h>

#include "Scene/TimeOfDayMath.h"

namespace
{
    // 許容値（40_検証 の許容値の表）。Tests/tolerances.json に「時刻と太陽の向き」の行が無いので、ここで 1 か所に持つ。
    constexpr double SUN_TOLERANCE = 1e-5;

    std::array<double, 3> ExpectedSunDirection(double time, double tilt_degrees)
    {
        const double phi = 2.0 * std::numbers::pi * (time - 0.25);
        const double tau = tilt_degrees * std::numbers::pi / 180.0;
        return {std::cos(phi), std::sin(phi) * std::cos(tau), -std::sin(phi) * std::sin(tau)};
    }

    void CheckDirection(const SDEngine::Float3& actual, const std::array<double, 3>& expected)
    {
        CHECK(std::abs(actual.x - expected[0]) <= SUN_TOLERANCE);
        CHECK(std::abs(actual.y - expected[1]) <= SUN_TOLERANCE);
        CHECK(std::abs(actual.z - expected[2]) <= SUN_TOLERANCE);
    }
}

// 受け入れ条件 1、2（FR-TOD-02）
TEST_CASE("sun direction at midnight, sunrise, noon and sunset matches the formula within 1e-5")
{
    for (const float tilt : {35.0f, 0.0f})
    {
        for (const float time : {0.0f, 0.25f, 0.5f, 0.75f})
        {
            CheckDirection(SDEngine::Scene::ComputeSunDirection(time, tilt), ExpectedSunDirection(time, tilt));
        }
    }
    // 意味の確かめ: 0.25 で東の地平（+X）、0.5 で真上（傾き 0）、0 で真下（傾き 0）
    const SDEngine::Float3 sunrise = SDEngine::Scene::ComputeSunDirection(0.25f, 35.0f);
    CHECK(sunrise.x == doctest::Approx(1.0f));
    CHECK(std::abs(sunrise.y) <= 1e-5f);
    CHECK(SDEngine::Scene::ComputeSunDirection(0.5f, 0.0f).y == doctest::Approx(1.0f));
    CHECK(SDEngine::Scene::ComputeSunDirection(0.0f, 0.0f).y == doctest::Approx(-1.0f));
}

TEST_CASE("time wraps to 0 when it passes 1.0 and the direction stays continuous")
{
    const float after = SDEngine::Scene::AdvanceTimeOfDay(0.99f, 3.0f, 120.0f); // 3 / 120 = 0.025 進む
    CHECK(after == doctest::Approx(0.015f).epsilon(1e-4));
    CheckDirection(SDEngine::Scene::ComputeSunDirection(after, 35.0f), ExpectedSunDirection(1.015, 35.0));
    // 1 フレームで 1 日以上進んでも 0 以上 1 未満
    const float many = SDEngine::Scene::AdvanceTimeOfDay(0.5f, 250.0f, 100.0f);
    CHECK(many >= 0.0f);
    CHECK(many < 1.0f);
    CHECK(many == doctest::Approx(0.0f).epsilon(1e-4));
}

TEST_CASE("sun light rotation points +Z along -s, including when -s is almost parallel to +Y")
{
    for (const float time : {0.0f, 0.1f, 0.25f, 0.5f, 0.75f})
    {
        const SDEngine::Float3 sun = SDEngine::Scene::ComputeSunDirection(time, 35.0f);
        const SDEngine::Quaternion q = SDEngine::Scene::ComputeSunLightRotation(sun);
        // +Z を q で回す。
        const SDEngine::Float3 forward{2.0f * (q.x * q.z + q.w * q.y), 2.0f * (q.y * q.z - q.w * q.x),
                                       1.0f - 2.0f * (q.x * q.x + q.y * q.y)};
        CHECK(std::abs(forward.x + sun.x) <= 1e-5f);
        CHECK(std::abs(forward.y + sun.y) <= 1e-5f);
        CHECK(std::abs(forward.z + sun.z) <= 1e-5f);
    }
    // 真上から真下を向くときも、有限の単位クォータニオンになる
    const SDEngine::Quaternion q = SDEngine::Scene::ComputeSunLightRotation({0.0f, 1.0f, 0.0f});
    CHECK(std::isfinite(q.w));
    CHECK(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w == doctest::Approx(1.0f).epsilon(1e-4));
}

// 受け入れ条件 3（FR-TOD-02）: エディタ（C#）が停止中に書く向きと同じ式。同じ表が
// Tests/Editor.Tests/Inspector/SunLightRotationTests.cs にもある。
TEST_CASE("sun light rotation matches the table shared with the editor's C# port")
{
    struct Row
    {
        float time;
        float tilt;
        std::array<float, 4> q;
    };
    const std::array<Row, 10> rows{{
        {0.0f, 35.0f, {0.0000000f, 0.8870108f, 0.4617486f, -0.0000000f}},
        {0.125f, 35.0f, {0.1523740f, 0.8243616f, 0.2630577f, -0.4775047f}},
        {0.25f, 0.0f, {0.0000000f, 0.7071068f, 0.0000000f, -0.7071068f}},
        {0.3f, 12.25f, {0.1116882f, -0.6743460f, 0.1042534f, 0.7224365f}},
        {0.5f, 35.0f, {0.4617486f, -0.0000000f, 0.0000000f, 0.8870108f}},
        {0.5f, 0.0f, {0.7071068f, -0.0000000f, -0.0000000f, 0.7071068f}},
        {0.6f, 35.0f, {0.3188757f, 0.4078011f, -0.1545294f, 0.8415089f}},
        {0.75f, 35.0f, {0.0000000f, 0.7071068f, -0.0000000f, 0.7071068f}},
        {0.8125f, 12.25f, {-0.1286534f, 0.7239107f, 0.1404562f, 0.6630789f}},
        {0.95f, -20.0f, {-0.4876102f, 0.3155884f, 0.1946909f, 0.7904022f}},
    }};
    for (const Row& row : rows)
    {
        const auto q =
            SDEngine::Scene::ComputeSunLightRotation(SDEngine::Scene::ComputeSunDirection(row.time, row.tilt));
        const std::array<float, 4> actual{q.x, q.y, q.z, q.w};
        // q と -q は同じ回転。
        double same = 0.0;
        double negated = 0.0;
        for (int i = 0; i < 4; ++i)
        {
            same = std::max(same, static_cast<double>(std::abs(actual[i] - row.q[i])));
            negated = std::max(negated, static_cast<double>(std::abs(actual[i] + row.q[i])));
        }
        CHECK(std::min(same, negated) <= SUN_TOLERANCE);
    }
}

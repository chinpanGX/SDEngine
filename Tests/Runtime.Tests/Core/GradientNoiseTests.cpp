#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>

#include <doctest/doctest.h>

#include "Common/RandomPoints.h"
#include "Core/GradientNoise.h"

using SDEngine::EvaluateCurlNoise;
using SDEngine::Vector3;
using SDEngine::Tests::MakeRandomPoint;

TEST_CASE("GradientNoise: known values")
{
    struct KnownValue
    {
        uint32_t seed;
        Vector3 position;
        int32_t octaves;
        Vector3 expected;
    };
    // 倍精度の、別に書いた計算で求めた値。
    constexpr KnownValue KNOWN_VALUES[] = {
        {1, {0.25f, 0.5f, 0.75f}, 1, {-0.37272f, -0.28205f, -0.01374f}},
        {1, {0.25f, 0.5f, 0.75f}, 2, {-0.22765f, -0.18804f, 0.80334f}},
        {1, {-1.3f, 2.6f, 0.1f}, 1, {-0.85864f, -1.88396f, 1.73600f}},
        {1, {-1.3f, 2.6f, 0.1f}, 2, {0.10256f, -1.27178f, 1.11795f}},
        {7, {10.5f, -3.25f, 4.125f}, 1, {-0.36994f, -0.28392f, -0.10573f}},
        {7, {10.5f, -3.25f, 4.125f}, 2, {-0.41529f, -0.87483f, 1.04796f}},
        {1, {3.0f, 4.0f, 5.0f}, 1, {1.0f, 2.0f, 0.0f}},
        {1, {3.0f, 4.0f, 5.0f}, 2, {0.66667f, 1.33333f, 0.66667f}},
    };
    constexpr float TOLERANCE = 0.0005f;
    for (const KnownValue& value : KNOWN_VALUES)
    {
        CAPTURE(value.seed);
        CAPTURE(value.position.x);
        CAPTURE(value.octaves);
        const Vector3 actual = EvaluateCurlNoise(value.position, value.seed, value.octaves);
        CHECK(std::abs(actual.x - value.expected.x) <= TOLERANCE);
        CHECK(std::abs(actual.y - value.expected.y) <= TOLERANCE);
        CHECK(std::abs(actual.z - value.expected.z) <= TOLERANCE);
    }
}

TEST_CASE("GradientNoise: no divergence")
{
    constexpr float DELTA = 0.001f;
    std::mt19937 random(1);
    double divergence_square = 0.0;
    double diagonal_square = 0.0;
    for (int32_t i = 0; i < 10000; ++i)
    {
        const Vector3 point = MakeRandomPoint(random, 10.0);
        const auto evaluate = [&point](float x, float y, float z) {
            return EvaluateCurlNoise({point.x + x, point.y + y, point.z + z}, 1, 1);
        };
        const double dx = (evaluate(DELTA, 0.0f, 0.0f).x - evaluate(-DELTA, 0.0f, 0.0f).x) / (2.0 * DELTA);
        const double dy = (evaluate(0.0f, DELTA, 0.0f).y - evaluate(0.0f, -DELTA, 0.0f).y) / (2.0 * DELTA);
        const double dz = (evaluate(0.0f, 0.0f, DELTA).z - evaluate(0.0f, 0.0f, -DELTA).z) / (2.0 * DELTA);
        divergence_square += (dx + dy + dz) * (dx + dy + dz);
        diagonal_square += (dx * dx + dy * dy + dz * dz) / 3.0;
    }
    CHECK(diagonal_square > 0.0);
    CHECK(std::sqrt(divergence_square) < std::sqrt(diagonal_square) * 0.01);
}

TEST_CASE("GradientNoise: continuous")
{
    std::mt19937 random(1);
    double max_length = 0.0;
    for (int32_t i = 0; i < 1000; ++i)
    {
        const Vector3 point = MakeRandomPoint(random, 10.0);
        std::array<float, 3> low{point.x, point.y, point.z};
        std::array<float, 3> high = low;
        const size_t axis = static_cast<size_t>(i) % 3;
        const float border = std::floor(low[axis]);
        low[axis] = border - 0.00005f;
        high[axis] = border + 0.00005f;
        const Vector3 a = EvaluateCurlNoise({low[0], low[1], low[2]}, 1, 1);
        const Vector3 b = EvaluateCurlNoise({high[0], high[1], high[2]}, 1, 1);
        CAPTURE(border);
        CHECK(std::hypot(a.x - b.x, a.y - b.y, a.z - b.z) < 0.005f);
        max_length = std::max<double>(max_length, std::hypot(a.x, a.y, a.z));
    }
    // いつも 0 を返すものを通さない。
    CHECK(max_length > 1.0);
}

TEST_CASE("GradientNoise: statistics")
{
    constexpr int32_t COUNT = 200000;
    constexpr double SPEED = 1.2583;
    constexpr double EXPECTED[] = {1.2537, 1.1815, 1.2405, 1.3364};
    for (int32_t octaves = 1; octaves <= 4; ++octaves)
    {
        std::mt19937 random(1);
        double square = 0.0;
        for (int32_t i = 0; i < COUNT; ++i)
        {
            const Vector3 value = EvaluateCurlNoise(MakeRandomPoint(random, 1000.0), 1, octaves);
            square += static_cast<double>(value.x) * value.x + static_cast<double>(value.y) * value.y +
                      static_cast<double>(value.z) * value.z;
        }
        CAPTURE(octaves);
        const double actual = std::sqrt(square / (3.0 * COUNT)) * SPEED;
        CAPTURE(actual);
        CHECK(std::abs(actual - EXPECTED[octaves - 1]) <= 0.02);
    }
}

TEST_CASE("GradientNoise: invalid positions")
{
    for (const float invalid : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                                -std::numeric_limits<float>::infinity(), 1e30f, -1e30f, 0x1p24f, -0x1p24f})
    {
        CAPTURE(invalid);
        for (const int32_t octaves : {1, 4})
        {
            CHECK(EvaluateCurlNoise({invalid, 0.5f, 0.5f}, 1, octaves) == Vector3{});
            CHECK(EvaluateCurlNoise({0.5f, invalid, 0.5f}, 1, octaves) == Vector3{});
            CHECK(EvaluateCurlNoise({0.5f, 0.5f, invalid}, 1, octaves) == Vector3{});
        }
    }
}

#include <cmath>

#include <doctest/doctest.h>

#include "Scene/UI/ScrollMath.h"

using SDEngine::Scene::CalculateScrollOverflow;
using SDEngine::Scene::RubberDelta;
using SDEngine::Scene::SmoothDamp;

TEST_CASE("scroll math: overflow")
{
    // 枠は 0〜200。
    CHECK(CalculateScrollOverflow(-50.0f, 150.0f, 0.0f, 200.0f, 0) == 100.0f);
    CHECK(CalculateScrollOverflow(50.0f, 350.0f, 0.0f, 200.0f, 0) == -50.0f);
    for (int32_t axis = 0; axis < 2; ++axis)
    {
        CAPTURE(axis);
        CHECK(CalculateScrollOverflow(0.0005f, 200.0f, 0.0f, 200.0f, axis) == 0.0f);
        CHECK(CalculateScrollOverflow(-0.0005f, 200.0f, 0.0f, 200.0f, axis) == 0.0f);
        CHECK(CalculateScrollOverflow(0.0f, 200.0f, 0.0f, 200.0f, axis) == 0.0f);
    }
    // 両方の端が内側にあるときは、X は左、Y は上に合わせる。
    CHECK(CalculateScrollOverflow(50.0f, 100.0f, 0.0f, 200.0f, 0) == -50.0f);
    CHECK(CalculateScrollOverflow(20.0f, 100.0f, 0.0f, 200.0f, 1) == 80.0f);
}

TEST_CASE("scroll math: rubber delta")
{
    CHECK(std::abs(RubberDelta(100.0f, 200.0f) - 43.1373f) <= 0.01f);
    CHECK(std::abs(RubberDelta(-100.0f, 200.0f) + 43.1373f) <= 0.01f);
    CHECK(RubberDelta(0.0f, 200.0f) == 0.0f);
    CHECK(RubberDelta(100.0f, 0.0f) == 0.0f);
}

TEST_CASE("scroll math: smooth damp")
{
    float velocity = 0.0f;
    CHECK(std::abs(SmoothDamp(-43.1373f, 0.0f, velocity, 0.1f, 0.05f) + 31.7770f) <= 0.01f);
    CHECK(velocity > 0.0f);

    velocity = 0.0f;
    const float immediate = SmoothDamp(-43.1373f, 0.0f, velocity, 0.0f, 0.05f);
    CHECK(std::isfinite(velocity));
    CHECK(immediate <= 0.0f);
    CHECK(immediate >= -0.01f);

    // 速さが大きくても、先を超えない。
    velocity = 10000.0f;
    CHECK(SmoothDamp(-1.0f, 0.0f, velocity, 0.1f, 0.05f) == 0.0f);
    CHECK(velocity == 0.0f);
}

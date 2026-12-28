#include <cmath>
#include <limits>
#include <optional>

#include <doctest/doctest.h>

#include "Scene/UI/ScrollMath.h"

using SDEngine::Scene::CalculateScrollOverflow;
using SDEngine::Scene::ComputeHandleAnchors;
using SDEngine::Scene::ComputeScrollbarDragValue;
using SDEngine::Scene::ComputeScrollbarSize;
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

TEST_CASE("scroll math: scrollbar values")
{
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    const auto is_near = [](float value, float expected) { return std::abs(value - expected) <= 0.0001f; };

    struct AnchorCase
    {
        float value;
        float size;
        bool is_reversed;
        float min;
        float max;
    };
    for (const AnchorCase& entry : {AnchorCase{0.25f, 0.2f, false, 0.2f, 0.4f},
                                    {0.25f, 0.2f, true, 0.6f, 0.8f},
                                    {0.5f, 1.0f, false, 0.0f, 1.0f},
                                    {0.5f, 0.0f, false, 0.5f, 0.5f},
                                    {0.5f, -0.5f, false, 0.5f, 0.5f},
                                    {0.5f, 1.5f, false, 0.0f, 1.0f},
                                    {-1.0f, 0.2f, false, 0.0f, 0.2f},
                                    {2.0f, 0.2f, false, 0.8f, 1.0f},
                                    {0.25f, NOT_A_NUMBER, false, 0.0f, 1.0f},
                                    {NOT_A_NUMBER, 0.2f, false, 0.0f, 0.2f},
                                    {NOT_A_NUMBER, 0.2f, true, 0.8f, 1.0f}})
    {
        CAPTURE(entry.value);
        CAPTURE(entry.size);
        CAPTURE(entry.is_reversed);
        const auto anchors = ComputeHandleAnchors(entry.value, entry.size, entry.is_reversed);
        CHECK(is_near(anchors.min, entry.min));
        CHECK(is_near(anchors.max, entry.max));
    }

    CHECK(is_near(ComputeScrollbarSize(800.0f, 200.0f, 0.0f), 0.25f));
    CHECK(is_near(ComputeScrollbarSize(800.0f, 200.0f, -43.1373f), 0.1961f));
    CHECK(is_near(ComputeScrollbarSize(800.0f, 200.0f, 43.1373f), 0.1961f));
    CHECK(ComputeScrollbarSize(800.0f, 200.0f, 300.0f) == 0.0f);
    CHECK(ComputeScrollbarSize(200.0f, 200.0f, 0.0f) == 1.0f);
    CHECK(ComputeScrollbarSize(0.0f, 200.0f, 0.0f) == 1.0f);
    CHECK(ComputeScrollbarSize(NOT_A_NUMBER, 200.0f, 0.0f) == 1.0f);
    CHECK(ComputeScrollbarSize(800.0f, NOT_A_NUMBER, 0.0f) == 1.0f);

    const auto check_value = [&](std::optional<float> value, float expected) {
        CAPTURE(expected);
        REQUIRE(value.has_value());
        CHECK(is_near(*value, expected));
    };
    check_value(ComputeScrollbarDragValue(100.0f, 0.0f, 200.0f, 50.0f, 0.25f, false), 0.5f);
    check_value(ComputeScrollbarDragValue(0.0f, -100.0f, 200.0f, 50.0f, 0.25f, false), 0.5f);
    check_value(ComputeScrollbarDragValue(60.0f, 0.0f, 200.0f, 50.0f, 0.25f, false), 0.2333f);
    check_value(ComputeScrollbarDragValue(60.0f, 0.0f, 200.0f, 50.0f, 0.25f, true), 0.7667f);
    check_value(ComputeScrollbarDragValue(190.0f, 0.0f, 200.0f, 50.0f, 0.25f, false), 1.0f);
    check_value(ComputeScrollbarDragValue(10.0f, 0.0f, 200.0f, 50.0f, 0.25f, false), 0.0f);
    check_value(ComputeScrollbarDragValue(100.0f, 0.0f, 200.0f, 0.0f, -0.5f, false), 0.5f);
    for (const float size : {1.0f, 1.5f, NOT_A_NUMBER})
    {
        CAPTURE(size);
        CHECK_FALSE(ComputeScrollbarDragValue(100.0f, 0.0f, 200.0f, 50.0f, size, false).has_value());
    }
    CHECK_FALSE(ComputeScrollbarDragValue(100.0f, 0.0f, 0.0f, 50.0f, 0.25f, false).has_value());
    CHECK_FALSE(ComputeScrollbarDragValue(NOT_A_NUMBER, 0.0f, 200.0f, 50.0f, 0.25f, false).has_value());
}

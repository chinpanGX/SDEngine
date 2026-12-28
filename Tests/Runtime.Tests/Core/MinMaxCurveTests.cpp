#include <random>

#include <doctest/doctest.h>

#include "Core/MinMaxCurve.h"
#include "Core/SrgbConversion.h"

using namespace SDEngine;

namespace
{
    constexpr float BYTE_STEP = 1.0f / 255.0f;
    constexpr Color RED{1.0f, 0.0f, 0.0f, 1.0f};
    constexpr Color BLUE{0.0f, 0.0f, 1.0f, 1.0f};
    constexpr Color BLACK{0.0f, 0.0f, 0.0f, 1.0f};
    constexpr Color WHITE{1.0f, 1.0f, 1.0f, 1.0f};

    // 0 から 1 への直線。
    Curve Line()
    {
        return Curve{{{0.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}, 2, 2};
    }

    Gradient BlackToWhite()
    {
        return Gradient{GradientMode::Blend, {{0.0f, BLACK}, {1.0f, WHITE}}, {{0.0f, 0.0f}, {1.0f, 1.0f}}};
    }

    void CheckGray(const Color& color, float srgb)
    {
        CHECK(LinearToSrgb(color.r) == doctest::Approx(srgb).epsilon(BYTE_STEP));
        CHECK(color.g == color.r);
        CHECK(color.b == color.r);
    }
}

TEST_CASE("MinMaxCurve: a value between two constants")
{
    MinMaxCurve value;
    value.min_max_state = MinMaxCurveMode::TwoConstants;
    value.min_scalar = 1.0f;
    value.scalar = 3.0f;

    // 種を固定して、毎回同じ並びにする。
    std::mt19937 random(12345);
    std::uniform_real_distribution<float> distribution(0.0f, 1.0f);
    constexpr int COUNT = 20000;
    double sum = 0.0;
    int outside = 0;
    for (int i = 0; i < COUNT; ++i)
    {
        const float result = EvaluateMinMaxCurve(value, 0.0f, distribution(random));
        if (result < 1.0f || result > 3.0f)
        {
            ++outside;
        }
        sum += result;
    }
    CHECK(outside == 0);
    CHECK(sum / COUNT == doctest::Approx(2.0).epsilon(0.02 / 3.0));
    CHECK(std::abs(sum / COUNT - 2.0) <= 0.02);
}

TEST_CASE("MinMaxCurve: a curve is multiplied by the scalar")
{
    MinMaxCurve value;
    value.min_max_state = MinMaxCurveMode::Curve;
    value.scalar = 4.0f;
    value.max_curve = Line();
    CHECK(EvaluateMinMaxCurve(value, 0.5f, 0.9f) == doctest::Approx(2.0f));

    value.min_max_state = MinMaxCurveMode::Constant;
    CHECK(EvaluateMinMaxCurve(value, 0.5f, 0.9f) == 4.0f);
}

TEST_CASE("MinMaxCurve: two curves use one ratio")
{
    MinMaxCurve value;
    value.min_max_state = MinMaxCurveMode::TwoCurves;
    value.scalar = 4.0f;
    value.min_curve = Line();
    value.max_curve = Curve{{{0.0f, 1.0f, 0.0f, 0.0f}}, 2, 2};
    CHECK(EvaluateMinMaxCurve(value, 0.5f, 0.0f) == doctest::Approx(2.0f));
    CHECK(EvaluateMinMaxCurve(value, 0.5f, 0.5f) == doctest::Approx(3.0f));
    CHECK(EvaluateMinMaxCurve(value, 0.5f, 1.0f) == doctest::Approx(4.0f));
}

TEST_CASE("MinMaxGradient: two colors share one ratio")
{
    MinMaxGradient value;
    value.min_max_state = MinMaxGradientMode::TwoColors;
    value.min_color = BLACK;
    value.max_color = WHITE;
    CheckGray(EvaluateMinMaxGradient(value, 0.0f, 0.3f), 0.3f);

    value.min_color = RED;
    value.max_color = BLUE;
    CHECK(EvaluateMinMaxGradient(value, 0.0f, 0.0f) == RED);
    CHECK(EvaluateMinMaxGradient(value, 0.0f, 1.0f) == BLUE);
}

TEST_CASE("MinMaxGradient: two gradients share one time and ratio")
{
    MinMaxGradient value;
    value.min_max_state = MinMaxGradientMode::TwoGradients;
    value.min_gradient = BlackToWhite();
    value.max_gradient = Gradient{GradientMode::Blend, {{0.0f, WHITE}}, {{0.0f, 1.0f}}};
    for (const auto& [ratio, expected] : {std::pair{0.0f, 0.5f}, std::pair{0.5f, 0.75f}, std::pair{1.0f, 1.0f}})
    {
        CAPTURE(ratio);
        const Color color = EvaluateMinMaxGradient(value, 0.5f, ratio);
        CheckGray(color, expected);
        CHECK(color.a == doctest::Approx(expected).epsilon(BYTE_STEP));
    }
}

TEST_CASE("MinMaxGradient: random color reads the gradient once")
{
    MinMaxGradient value;
    value.min_max_state = MinMaxGradientMode::RandomColor;
    value.max_gradient = BlackToWhite();
    const Color first = EvaluateMinMaxGradient(value, 0.0f, 0.25f);
    CheckGray(first, 0.25f);
    CHECK(EvaluateMinMaxGradient(value, 0.5f, 0.25f) == first);
    CHECK(EvaluateMinMaxGradient(value, 1.0f, 0.25f) == first);
}

TEST_CASE("MinMaxGradient: color and gradient ignore the ratio")
{
    MinMaxGradient value;
    value.max_color = RED;
    value.min_color = BLUE;
    value.max_gradient = BlackToWhite();
    value.min_gradient = Gradient{GradientMode::Blend, {{0.0f, BLUE}}, {{0.0f, 1.0f}}};
    for (const float ratio : {0.0f, 1.0f})
    {
        CAPTURE(ratio);
        value.min_max_state = MinMaxGradientMode::Color;
        CHECK(EvaluateMinMaxGradient(value, 0.5f, ratio) == RED);
        value.min_max_state = MinMaxGradientMode::Gradient;
        CheckGray(EvaluateMinMaxGradient(value, 0.5f, ratio), 0.5f);
    }
}

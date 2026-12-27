#include <cmath>
#include <limits>

#include <doctest/doctest.h>

#include "Scene/FixedStepClock.h"

using SDEngine::Scene::FixedStepClock;

namespace
{
    bool IsNear(float value, float expected)
    {
        return std::abs(value - expected) < 0.00001f;
    }
}

TEST_CASE("fixed step clock: alpha and accumulated time")
{
    FixedStepClock clock;
    CHECK(clock.Advance(0.05f) == 2);
    // 割合は、刻んだあとの残りから出す。
    CHECK(IsNear(clock.GetAccumulatedSeconds(), 0.01f));
    CHECK(IsNear(clock.GetAlpha(), 0.5f));
}

TEST_CASE("fixed step clock: bad delta is ignored")
{
    FixedStepClock clock;
    CHECK(clock.Advance(std::numeric_limits<float>::quiet_NaN()) == 0);
    CHECK(clock.Advance(-1.0f) == 0);
    CHECK(clock.Advance(std::numeric_limits<float>::infinity()) == 16); // 上限の 0.3333333 秒ぶん
    CHECK(clock.Advance(0.02f) == 1);                                   // 残り 0.0133333 + 0.02 = 1.67 刻み
}

TEST_CASE("fixed step clock: changing the step keeps the remainder")
{
    FixedStepClock clock;
    CHECK(clock.Advance(0.015f) == 0);

    clock.SetStepSeconds(0.01f);
    CHECK(clock.GetStepSeconds() == 0.01f);
    CHECK(IsNear(clock.GetAccumulatedSeconds(), 0.015f));
    CHECK(clock.GetAlpha() == 1.0f);

    CHECK(clock.Advance(0.0f) == 0); // 時間が進まないフレームは、残りも刻まない
    CHECK(IsNear(clock.GetAccumulatedSeconds(), 0.015f));
    CHECK(clock.GetAlpha() == 1.0f);

    CHECK(clock.Advance(0.006f) == 2);
    CHECK(IsNear(clock.GetAccumulatedSeconds(), 0.001f));
    CHECK(IsNear(clock.GetAlpha(), 0.1f));
}

TEST_CASE("fixed step clock: reset clears the time and keeps the step")
{
    FixedStepClock clock;
    clock.SetStepSeconds(0.01f);
    CHECK(clock.Advance(0.015f) == 1);
    clock.Reset();
    CHECK(clock.GetAccumulatedSeconds() == 0.0f);
    CHECK(clock.GetStepSeconds() == 0.01f);
}

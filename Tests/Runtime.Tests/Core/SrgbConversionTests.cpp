#include <array>

#include <doctest/doctest.h>

#include "Core/SrgbConversion.h"

using namespace SDEngine;

TEST_CASE("SrgbConversion: known values")
{
    // 負の値と 1 より大きい値も、切らずに変換する。
    const std::array<std::pair<float, float>, 6> values{{
        {-0.1f, -1.292f},
        {0.0f, 0.0f},
        {0.002f, 0.02584f},
        {0.5f, 0.735357f},
        {1.0f, 1.0f},
        {2.0f, 1.353256f},
    }};
    for (const auto& [linear, srgb] : values)
    {
        CAPTURE(linear);
        CHECK(LinearToSrgb(linear) == doctest::Approx(srgb).epsilon(1e-5));
        CHECK(SrgbToLinear(LinearToSrgb(linear)) == doctest::Approx(linear).epsilon(1e-5));
    }
}

#include <array>
#include <cmath>
#include <cstdint>

#include <doctest/doctest.h>

#include "Shaders/PathTracer/PathTracerRandom.h"

using namespace SDEngine::RenderPipeline;

namespace
{
    constexpr uint32_t SIZE = 256;
    constexpr uint32_t SEED = 1;

    // 画素のサンプル 0 番の乱数の列の、最初の 16 個。
    std::array<float, 16> FirstNumbers(uint32_t x, uint32_t y)
    {
        std::array<float, 16> numbers{};
        uint32_t state = MakeSampleSeed(x, y, 0, SEED);
        for (float& number : numbers)
        {
            number = NextRandomFloat(state);
        }
        return numbers;
    }
}

// パストレーサの乱数（FR-GI-02）。GPU を使わない。
TEST_CASE("path tracer random numbers are uniform and do not repeat between neighbouring pixels")
{
    constexpr uint32_t SAMPLES = 64;
    double sum = 0.0;
    uint32_t repeated_neighbours = 0;
    for (uint32_t y = 0; y < SIZE; ++y)
    {
        for (uint32_t x = 0; x < SIZE; ++x)
        {
            for (uint32_t sample = 0; sample < SAMPLES; ++sample)
            {
                uint32_t state = MakeSampleSeed(x, y, sample, SEED);
                const float number = NextRandomFloat(state);
                REQUIRE(number >= 0.0f);
                REQUIRE(number < 1.0f);
                sum += number;
            }
            const auto numbers = FirstNumbers(x, y);
            if (x + 1 < SIZE && numbers == FirstNumbers(x + 1, y))
            {
                ++repeated_neighbours;
            }
            if (y + 1 < SIZE && numbers == FirstNumbers(x, y + 1))
            {
                ++repeated_neighbours;
            }
        }
    }
    const double mean = sum / (static_cast<double>(SIZE) * SIZE * SAMPLES);
    CHECK(std::abs(mean - 0.5) < 0.001);
    CHECK(repeated_neighbours == 0);
}

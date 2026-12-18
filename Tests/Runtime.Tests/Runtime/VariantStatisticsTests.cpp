#include <array>
#include <span>

#include <doctest/doctest.h>

#include "Runtime/VariantStatistics.h"

using SDEngine::Median;
using SDEngine::MedianRatio;

TEST_CASE("VariantStatistics: 5 つの中央値は、並べた 3 つ目")
{
    const std::array<double, 5> values{3.0, 1.0, 5.0, 2.0, 4.0};
    CHECK(Median(values).value() == doctest::Approx(3.0));
}

TEST_CASE("VariantStatistics: 偶数の中央値は、真ん中の 2 つの平均")
{
    const std::array<double, 4> values{1.0, 4.0, 2.0, 3.0};
    CHECK(Median(values).value() == doctest::Approx(2.5));
}

TEST_CASE("VariantStatistics: 1 つの中央値は、その値")
{
    const std::array<double, 1> values{1.75};
    CHECK(Median(values).value() == 1.75);
}

TEST_CASE("VariantStatistics: 比は、中央値どうし（on / off）")
{
    const std::array<double, 5> off{2.0, 2.2, 1.8, 2.1, 1.9};
    const std::array<double, 5> on{1.8, 1.9, 2.0, 1.7, 1.6};
    CHECK(MedianRatio(off, on).value() == doctest::Approx(1.8 / 2.0));
}

TEST_CASE("VariantStatistics: 空の入力はエラー")
{
    const std::array<double, 1> one{1.0};
    CHECK_FALSE(Median(std::span<const double>{}).has_value());
    CHECK_FALSE(MedianRatio(std::span<const double>{}, one).has_value());
    CHECK_FALSE(MedianRatio(one, std::span<const double>{}).has_value());
}

TEST_CASE("VariantStatistics: 1 つ目の中央値が 0 なら、比はエラー")
{
    const std::array<double, 1> zero{0.0};
    const std::array<double, 1> one{1.0};
    CHECK_FALSE(MedianRatio(zero, one).has_value());
}

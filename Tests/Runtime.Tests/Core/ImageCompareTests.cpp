#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Core/ImageCompare.h"

// 誤差の計算（FR-TST-01）。GPU を使わない。
TEST_CASE("identical images have zero error")
{
    const std::vector<uint8_t> image(16 * 16 * 4, 128);
    const auto result = SDEngine::CompareImages(image, image, 16, 16);
    CHECK(result.mean_absolute_error == 0.0);
    CHECK(result.max_error == 0.0);
    CHECK(result.is_identical);
}

TEST_CASE("one pixel off by 10 gives max error 10/255 and a small mean error")
{
    std::vector<uint8_t> a(16 * 16 * 4, 128);
    std::vector<uint8_t> b = a;
    b[0] = 138;
    const auto result = SDEngine::CompareImages(a, b, 16, 16);
    CHECK(result.max_error == doctest::Approx(10.0 / 255.0));
    CHECK(result.mean_absolute_error == doctest::Approx(10.0 / 255.0 / (16 * 16 * 4)));
    CHECK_FALSE(result.is_identical);
}

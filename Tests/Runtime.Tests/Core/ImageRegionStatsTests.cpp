#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Core/ImageRegionStats.h"

namespace
{
    std::vector<uint8_t> MakeSolidRgba8(uint32_t width, uint32_t height, uint8_t red, uint8_t green, uint8_t blue)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
        for (size_t index = 0; index < pixels.size(); index += 4)
        {
            pixels[index] = red;
            pixels[index + 1] = green;
            pixels[index + 2] = blue;
            pixels[index + 3] = 255;
        }
        return pixels;
    }

    void SetPixel(std::vector<uint8_t>& pixels, uint32_t width, uint32_t x, uint32_t y, uint8_t value)
    {
        const size_t offset = (static_cast<size_t>(y) * width + x) * 4;
        pixels[offset] = value;
        pixels[offset + 1] = value;
        pixels[offset + 2] = value;
    }
}

TEST_SUITE("ImageRegionStats")
{
    TEST_CASE("一様な灰色の領域の Y の平均は線形の値になる")
    {
        // sRGB の 128 は線形でおよそ 0.2159
        const auto image = MakeSolidRgba8(8, 8, 128, 128, 128);
        const auto stats = SDEngine::MeasureRegion(image, 8, 8, {0, 0, 8, 8});
        CHECK(stats.luminance_mean == doctest::Approx(0.2159).epsilon(0.01));
        CHECK(stats.luminance_variance == doctest::Approx(0.0));
        CHECK(stats.edge_pixel_count == 0);
        CHECK(stats.pixel_count == 64);
    }

    TEST_CASE("期待の向きと逆なら FAIL")
    {
        const SDEngine::ResponseExpectation expectation{.relative_threshold = 0.05f};
        CHECK(SDEngine::EvaluateResponse(0.2f, 0.3f, expectation).passed);
        CHECK_FALSE(SDEngine::EvaluateResponse(0.2f, 0.205f, expectation).passed);
        CHECK_FALSE(SDEngine::EvaluateResponse(0.3f, 0.2f, expectation).passed);
    }

    TEST_CASE("0 から増える値は PASS、0 のままは FAIL")
    {
        const SDEngine::ResponseExpectation expectation{.relative_threshold = 0.05f};
        CHECK(SDEngine::EvaluateResponse(0.0, 0.3, expectation).passed);
        CHECK_FALSE(SDEngine::EvaluateResponse(0.0, 0.0, expectation).passed);
    }

    TEST_CASE("変わらない期待は、相対の差が閾値以内なら向きによらず PASS")
    {
        const SDEngine::ResponseExpectation expectation{.relative_threshold = 0.05f, .is_unchanged = true};
        CHECK(SDEngine::EvaluateResponse(0.2, 0.205, expectation).passed);
        CHECK(SDEngine::EvaluateResponse(0.205, 0.2, expectation).passed);
        CHECK(SDEngine::EvaluateResponse(0.0, 0.0, expectation).passed);
        CHECK_FALSE(SDEngine::EvaluateResponse(0.2, 0.3, expectation).passed);
        CHECK_FALSE(SDEngine::EvaluateResponse(0.3, 0.2, expectation).passed);
    }

    TEST_CASE("赤の領域は R の平均だけが残る")
    {
        const auto image = MakeSolidRgba8(4, 4, 255, 0, 0);
        const auto stats = SDEngine::MeasureRegion(image, 4, 4, {0, 0, 4, 4});
        CHECK(stats.red_mean == doctest::Approx(1.0));
        CHECK(stats.green_mean == doctest::Approx(0.0));
        CHECK(stats.blue_mean == doctest::Approx(0.0));
        CHECK(stats.luminance_mean == doctest::Approx(0.2126));
    }

    TEST_CASE("metric の名前で、測った値を取り出す")
    {
        const auto image = MakeSolidRgba8(4, 4, 255, 128, 0);
        const auto stats = SDEngine::MeasureRegion(image, 4, 4, {0, 0, 4, 4});
        CHECK(SDEngine::ReadRegionMetric(stats, "luminance_mean").value_or(-1.0) ==
              doctest::Approx(stats.luminance_mean));
        CHECK(SDEngine::ReadRegionMetric(stats, "red_mean").value_or(-1.0) == doctest::Approx(1.0));
        CHECK(SDEngine::ReadRegionMetric(stats, "edge_pixel_count").value_or(-1.0) == doctest::Approx(0.0));
        CHECK_FALSE(SDEngine::ReadRegionMetric(stats, "unknown_metric").has_value());
    }

    TEST_CASE("色の比は、2 つの色の平均の比になる")
    {
        // sRGB の 128 は線形でおよそ 0.2159
        const auto image = MakeSolidRgba8(4, 4, 255, 128, 0);
        const auto stats = SDEngine::MeasureRegion(image, 4, 4, {0, 0, 4, 4});
        CHECK(SDEngine::ReadRegionMetric(stats, "red_green_ratio").value_or(-1.0) ==
              doctest::Approx(1.0 / 0.2159).epsilon(0.01));
        CHECK(SDEngine::ReadRegionMetric(stats, "green_red_ratio").value_or(-1.0) ==
              doctest::Approx(0.2159).epsilon(0.01));
        CHECK(SDEngine::ReadRegionMetric(stats, "blue_red_ratio").value_or(-1.0) == doctest::Approx(0.0));
        // 分母が 0 なら比にできないので 0
        CHECK(SDEngine::ReadRegionMetric(stats, "red_blue_ratio").value_or(-1.0) == doctest::Approx(0.0));
        CHECK_FALSE(SDEngine::ReadRegionMetric(stats, "red_alpha_ratio").has_value());
        CHECK_FALSE(SDEngine::ReadRegionMetric(stats, "red_ratio").has_value());
    }

    TEST_CASE("矩形の外の画素は測らない")
    {
        // 左半分が黒、右半分が白。右半分だけを測ると白になる。
        auto image = MakeSolidRgba8(8, 4, 0, 0, 0);
        for (uint32_t y = 0; y < 4; ++y)
        {
            for (uint32_t x = 4; x < 8; ++x)
            {
                SetPixel(image, 8, x, y, 255);
            }
        }
        const auto right = SDEngine::MeasureRegion(image, 8, 4, {4, 0, 4, 4});
        CHECK(right.luminance_mean == doctest::Approx(1.0));
        CHECK(right.edge_pixel_count == 0);

        // 全体では、平均が半分、分散が 0.25、境目の 1 列（4 画素）が縁になる。
        const auto whole = SDEngine::MeasureRegion(image, 8, 4, {0, 0, 8, 4});
        CHECK(whole.luminance_mean == doctest::Approx(0.5));
        CHECK(whole.luminance_variance == doctest::Approx(0.25));
        CHECK(whole.edge_pixel_count == 4);

        // 画像からはみ出す矩形は、画像の中だけを測る。
        const auto clipped = SDEngine::MeasureRegion(image, 8, 4, {6, 2, 100, 100});
        CHECK(clipped.pixel_count == 4);
    }

    TEST_CASE("2 枚の画像の領域の差は、基準の Y の平均に対する比になる")
    {
        const auto reference = MakeSolidRgba8(8, 4, 255, 255, 255);
        CHECK(SDEngine::MeasureRegionDifference(reference, reference, 8, 4, {0, 0, 8, 4}) == doctest::Approx(0.0));

        // 左半分だけを黒にすると、全体では Y の差の平均が 0.5、基準の Y の平均が 1。
        auto image = reference;
        for (uint32_t y = 0; y < 4; ++y)
        {
            for (uint32_t x = 0; x < 4; ++x)
            {
                SetPixel(image, 8, x, y, 0);
            }
        }
        CHECK(SDEngine::MeasureRegionDifference(image, reference, 8, 4, {0, 0, 8, 4}) == doctest::Approx(0.5));
        // 右半分は同じなので 0。画像からはみ出す分は測らない。
        CHECK(SDEngine::MeasureRegionDifference(image, reference, 8, 4, {4, 0, 100, 100}) == doctest::Approx(0.0));

        // 基準が黒でも、0 で割らない。
        const auto black = MakeSolidRgba8(8, 4, 0, 0, 0);
        CHECK(SDEngine::MeasureRegionDifference(black, black, 8, 4, {0, 0, 8, 4}) == doctest::Approx(0.0));
    }

    TEST_CASE("等しくてもよい期待は、下がったときだけ FAIL")
    {
        const SDEngine::ResponseExpectation not_decrease{.allows_equal = true};
        CHECK(SDEngine::EvaluateResponse(1.0, 1.0, not_decrease).passed);
        CHECK(SDEngine::EvaluateResponse(1.0, 1.01, not_decrease).passed);
        CHECK_FALSE(SDEngine::EvaluateResponse(1.0, 0.99, not_decrease).passed);
        // 既定の期待は、閾値を超えて大きくならないと FAIL のまま。
        CHECK_FALSE(SDEngine::EvaluateResponse(1.0, 1.0, {}).passed);
    }
}

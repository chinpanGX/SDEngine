#include "pch.h"

#include "Core/ImageRegionStats.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string_view>
#include <vector>

#include "Core/Assert.h"

namespace SDEngine
{
    namespace
    {
        // sRGB の 8 bit の値を線形に戻す表。
        std::array<double, 256> MakeSrgbToLinearTable()
        {
            std::array<double, 256> table{};
            for (size_t index = 0; index < table.size(); ++index)
            {
                const double encoded = static_cast<double>(index) / 255.0;
                table[index] = encoded <= 0.04045 ? encoded / 12.92 : std::pow((encoded + 0.055) / 1.055, 2.4);
            }
            return table;
        }
    }

    RegionStats MeasureRegion(std::span<const uint8_t> pixels, uint32_t width, uint32_t height, const ImageRect& rect,
                              double gradient_threshold)
    {
        Check(pixels.size() == static_cast<uint64_t>(width) * height * 4, "測る画像の大きさが、幅と高さに合っていない");
        static const std::array<double, 256> SRGB_TO_LINEAR = MakeSrgbToLinearTable();

        const uint32_t left = std::min(rect.x, width);
        const uint32_t top = std::min(rect.y, height);
        const uint32_t region_width = std::min(rect.width, width - left);
        const uint32_t region_height = std::min(rect.height, height - top);
        RegionStats stats;
        stats.pixel_count = region_width * region_height;
        if (stats.pixel_count == 0)
        {
            return stats;
        }

        // 縁を数えるのに隣の Y が要るので、矩形の中の Y を先に並べる。
        std::vector<double> luminance(stats.pixel_count);
        double red_sum = 0.0;
        double green_sum = 0.0;
        double blue_sum = 0.0;
        double luminance_sum = 0.0;
        for (uint32_t y = 0; y < region_height; ++y)
        {
            for (uint32_t x = 0; x < region_width; ++x)
            {
                const size_t offset = (static_cast<size_t>(top + y) * width + left + x) * 4;
                const double red = SRGB_TO_LINEAR[pixels[offset]];
                const double green = SRGB_TO_LINEAR[pixels[offset + 1]];
                const double blue = SRGB_TO_LINEAR[pixels[offset + 2]];
                const double value = 0.2126 * red + 0.7152 * green + 0.0722 * blue;
                luminance[static_cast<size_t>(y) * region_width + x] = value;
                red_sum += red;
                green_sum += green;
                blue_sum += blue;
                luminance_sum += value;
            }
        }
        const double count = static_cast<double>(stats.pixel_count);
        stats.red_mean = red_sum / count;
        stats.green_mean = green_sum / count;
        stats.blue_mean = blue_sum / count;
        stats.luminance_mean = luminance_sum / count;

        double squared_sum = 0.0;
        for (uint32_t y = 0; y < region_height; ++y)
        {
            for (uint32_t x = 0; x < region_width; ++x)
            {
                const size_t index = static_cast<size_t>(y) * region_width + x;
                const double value = luminance[index];
                squared_sum += (value - stats.luminance_mean) * (value - stats.luminance_mean);
                // 矩形の端の画素は、矩形の外の隣とは比べない（外の物の縁を数えないため）。
                const double right = x + 1 < region_width ? std::abs(luminance[index + 1] - value) : 0.0;
                const double below = y + 1 < region_height ? std::abs(luminance[index + region_width] - value) : 0.0;
                if (std::max(right, below) > gradient_threshold)
                {
                    ++stats.edge_pixel_count;
                }
            }
        }
        stats.luminance_variance = squared_sum / count;
        return stats;
    }

    ResponseResult EvaluateResponse(double smaller, double larger, const ResponseExpectation& expectation)
    {
        const double base = std::max(std::abs(smaller), std::abs(larger));
        ResponseResult result;
        result.relative_change = base > 0.0 ? (larger - smaller) / base : 0.0;
        const double threshold = static_cast<double>(expectation.relative_threshold);
        if (expectation.is_unchanged)
        {
            result.passed = std::abs(result.relative_change) <= threshold;
        }
        else if (expectation.allows_equal)
        {
            result.passed = result.relative_change >= 0.0;
        }
        else
        {
            result.passed = result.relative_change > threshold;
        }
        return result;
    }

    std::optional<double> ReadRegionMetric(const RegionStats& stats, std::string_view metric)
    {
        if (metric == "luminance_mean")
        {
            return stats.luminance_mean;
        }
        if (metric == "luminance_variance")
        {
            return stats.luminance_variance;
        }
        if (metric == "edge_pixel_count")
        {
            return static_cast<double>(stats.edge_pixel_count);
        }
        const auto read_color = [&stats](std::string_view name) -> std::optional<double> {
            if (name == "red")
            {
                return stats.red_mean;
            }
            if (name == "green")
            {
                return stats.green_mean;
            }
            if (name == "blue")
            {
                return stats.blue_mean;
            }
            return std::nullopt;
        };
        constexpr std::string_view MEAN_SUFFIX = "_mean";
        constexpr std::string_view RATIO_SUFFIX = "_ratio";
        if (metric.ends_with(MEAN_SUFFIX))
        {
            return read_color(metric.substr(0, metric.size() - MEAN_SUFFIX.size()));
        }
        const size_t separator = metric.find('_');
        if (metric.ends_with(RATIO_SUFFIX) && separator < metric.size() - RATIO_SUFFIX.size())
        {
            const auto numerator = read_color(metric.substr(0, separator));
            const auto denominator =
                read_color(metric.substr(separator + 1, metric.size() - RATIO_SUFFIX.size() - separator - 1));
            if (numerator && denominator)
            {
                return *denominator > 0.0 ? *numerator / *denominator : 0.0;
            }
        }
        return std::nullopt;
    }

    double MeasureRegionDifference(std::span<const uint8_t> pixels, std::span<const uint8_t> reference, uint32_t width,
                                   uint32_t height, const ImageRect& rect)
    {
        Check(pixels.size() == static_cast<uint64_t>(width) * height * 4, "測る画像の大きさが、幅と高さに合っていない");
        Check(reference.size() == pixels.size(), "基準の画像の大きさが、測る画像と合っていない");
        static const std::array<double, 256> SRGB_TO_LINEAR = MakeSrgbToLinearTable();
        const auto luminance_at = [](std::span<const uint8_t> image, size_t offset) {
            return 0.2126 * SRGB_TO_LINEAR[image[offset]] + 0.7152 * SRGB_TO_LINEAR[image[offset + 1]] +
                   0.0722 * SRGB_TO_LINEAR[image[offset + 2]];
        };

        const uint32_t left = std::min(rect.x, width);
        const uint32_t top = std::min(rect.y, height);
        const uint32_t right = left + std::min(rect.width, width - left);
        const uint32_t bottom = top + std::min(rect.height, height - top);
        double difference_sum = 0.0;
        double reference_sum = 0.0;
        for (uint32_t y = top; y < bottom; ++y)
        {
            for (uint32_t x = left; x < right; ++x)
            {
                const size_t offset = (static_cast<size_t>(y) * width + x) * 4;
                const double base = luminance_at(reference, offset);
                difference_sum += std::abs(luminance_at(pixels, offset) - base);
                reference_sum += base;
            }
        }
        // 基準が黒（Y の合計が 0）なら比にできないので、差の合計をそのまま返す（どちらも黒なら 0）。
        return reference_sum > 0.0 ? difference_sum / reference_sum : difference_sum;
    }
}

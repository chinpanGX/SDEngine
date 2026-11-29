#include "pch.h"

#include "Core/ImageCompare.h"

#include "Core/Assert.h"

#include <FLIP.h>

namespace SDEngine
{
    ImageCompareResult CompareImages(std::span<const uint8_t> a, std::span<const uint8_t> b, uint32_t width,
                                     uint32_t height)
    {
        const uint64_t byte_count = static_cast<uint64_t>(width) * height * 4;
        Check(a.size() == byte_count && b.size() == byte_count, "比べる 2 枚の画像の大きさが、幅と高さに合っていない");

        uint64_t total_difference = 0;
        uint32_t max_difference = 0;
        for (uint64_t index = 0; index < byte_count; ++index)
        {
            const uint32_t difference = a[index] > b[index] ? a[index] - b[index] : b[index] - a[index];
            total_difference += difference;
            max_difference = std::max(max_difference, difference);
        }

        ImageCompareResult result;
        if (byte_count > 0)
        {
            result.mean_absolute_error =
                static_cast<double>(total_difference) / static_cast<double>(byte_count) / 255.0;
        }
        result.max_error = static_cast<double>(max_difference) / 255.0;
        result.is_identical = max_difference == 0;
        return result;
    }

    double ComputeFlipMean(std::span<const uint8_t> a, std::span<const uint8_t> b, uint32_t width, uint32_t height)
    {
        const uint64_t pixel_count = static_cast<uint64_t>(width) * height;
        Check(a.size() == pixel_count * 4 && b.size() == pixel_count * 4,
              "比べる 2 枚の画像の大きさが、幅と高さに合っていない");
        if (pixel_count == 0)
        {
            return 0.0;
        }

        // FLIP のツールが PNG を読むときと同じく、8 bit の sRGB を 0〜1 にして線形 RGB に戻してから渡す。
        // FLIP::image はコピーできないので、作ってから中身を入れる。
        std::vector<float> rgb(pixel_count * 3);
        auto fill_flip_image = [&](std::span<const uint8_t> rgba, FLIP::image<FLIP::color3>& image) {
            for (uint64_t index = 0; index < pixel_count; ++index)
            {
                for (uint64_t channel = 0; channel < 3; ++channel)
                {
                    rgb[index * 3 + channel] = static_cast<float>(rgba[index * 4 + channel]) / 255.0f;
                }
            }
            image.setPixels(rgb.data(), static_cast<int>(width), static_cast<int>(height));
            image.sRGBToLinearRGB();
        };
        FLIP::image<FLIP::color3> reference(static_cast<int>(width), static_cast<int>(height));
        FLIP::image<FLIP::color3> test(static_cast<int>(width), static_cast<int>(height));
        fill_flip_image(a, reference);
        fill_flip_image(b, test);
        FLIP::image<float> error_map(static_cast<int>(width), static_cast<int>(height), 0.0f);
        FLIP::Parameters parameters;
        FLIP::evaluate(reference, test, false, parameters, error_map);

        double sum = 0.0;
        for (int y = 0; y < error_map.getHeight(); ++y)
        {
            for (int x = 0; x < error_map.getWidth(); ++x)
            {
                sum += error_map.get(x, y);
            }
        }
        return sum / static_cast<double>(pixel_count);
    }
}

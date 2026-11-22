#include "pch.h"

#include "Core/ImageCompare.h"

#include "Core/Assert.h"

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
            result.mean_absolute_error = static_cast<double>(total_difference) / static_cast<double>(byte_count) / 255.0;
        }
        result.max_error = static_cast<double>(max_difference) / 255.0;
        result.is_identical = max_difference == 0;
        return result;
    }
}

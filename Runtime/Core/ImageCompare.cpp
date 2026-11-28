#include "pch.h"

#include "Core/ImageCompare.h"

#include <cmath>
#include <fstream>
#include <limits>
#include <string>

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
            result.mean_absolute_error =
                static_cast<double>(total_difference) / static_cast<double>(byte_count) / 255.0;
        }
        result.max_error = static_cast<double>(max_difference) / 255.0;
        result.is_identical = max_difference == 0;
        return result;
    }

    double ComputeRelativeMeanError(std::span<const float> a, std::span<const float> b)
    {
        Check(a.size() == b.size(), "比べる 2 枚の画像の大きさが合っていない");
        double difference = 0.0;
        double reference = 0.0;
        for (size_t index = 0; index < a.size(); ++index)
        {
            difference += std::abs(static_cast<double>(a[index]) - static_cast<double>(b[index]));
            reference += std::abs(static_cast<double>(b[index]));
        }
        if (reference == 0.0)
        {
            return difference == 0.0 ? 0.0 : std::numeric_limits<double>::infinity();
        }
        return difference / reference;
    }

    Result<void> WritePfm(const std::filesystem::path& path, std::span<const float> rgb, uint32_t width,
                          uint32_t height)
    {
        const size_t row_floats = static_cast<size_t>(width) * 3;
        Check(rgb.size() == row_floats * height, "PFM に書く画像の大きさが、幅と高さに合っていない");
        std::ofstream file(path, std::ios::binary);
        if (!file)
        {
            return std::unexpected(E_FAIL);
        }
        // 縮尺が負なら、リトルエンディアン。
        file << "PF\n" << width << ' ' << height << "\n-1.0\n";
        for (uint32_t row = height; row-- > 0;)
        {
            file.write(reinterpret_cast<const char*>(rgb.data() + row * row_floats),
                       static_cast<std::streamsize>(row_floats * sizeof(float)));
        }
        if (!file)
        {
            return std::unexpected(E_FAIL);
        }
        return {};
    }

    Result<FloatRgbImage> ReadPfm(const std::filesystem::path& path)
    {
        // shortcut: 自分が書く形（"PF"、リトルエンディアン）だけを読む, 外の道具の
        // PFM（"Pf"、ビッグエンディアン）を読むときに広げる
        constexpr uint32_t MAX_SIZE = 16384;
        std::ifstream file(path, std::ios::binary);
        std::string magic;
        FloatRgbImage image;
        float scale = 0.0f;
        file >> magic >> image.width >> image.height >> scale;
        // ヘッダと画素の間の空白は 1 文字だけ。
        file.get();
        if (!file || magic != "PF" || scale >= 0.0f || image.width > MAX_SIZE || image.height > MAX_SIZE)
        {
            return std::unexpected(E_FAIL);
        }
        const size_t row_floats = static_cast<size_t>(image.width) * 3;
        image.rgb.resize(row_floats * image.height);
        for (uint32_t row = image.height; row-- > 0;)
        {
            file.read(reinterpret_cast<char*>(image.rgb.data() + row * row_floats),
                      static_cast<std::streamsize>(row_floats * sizeof(float)));
        }
        if (!file)
        {
            return std::unexpected(E_FAIL);
        }
        return image;
    }
}

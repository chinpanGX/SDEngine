#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

#include "Core/Result.h"

namespace SDEngine
{
    struct ImageCompareResult
    {
        // 全画素の全チャンネル（A を含む）の差の平均。0〜1 の値（255 で割った値）。
        double mean_absolute_error = 0.0;
        // 全画素の全チャンネルの差の最大。0〜1 の値。
        double max_error = 0.0;
        bool is_identical = true;
    };

    // 同じ大きさの 2 枚の RGBA8 の画像を比べる。大きさが合わないのは呼び出し側のバグなので、Check で止める。
    [[nodiscard]] ImageCompareResult CompareImages(std::span<const uint8_t> a, std::span<const uint8_t> b,
                                                   uint32_t width, uint32_t height);

    // 相対平均誤差 Σ|a − b| / Σ|b|（FR-GI-02）。b は基準の画像。b の合計が 0 のときは、a も 0 なら 0、ほかは無限大。
    // 大きさが合わないのは呼び出し側のバグなので、Check で止める。
    [[nodiscard]] double ComputeRelativeMeanError(std::span<const float> a, std::span<const float> b);

    // float の RGB の画像。rgb は上の行から、1 画素 3 つ。
    struct FloatRgbImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<float> rgb;
    };

    // PFM（"PF"、32bit float の RGB、リトルエンディアン。ファイルの中の行は下から上）で書く、読む。
    [[nodiscard]] Result<void> WritePfm(const std::filesystem::path& path, std::span<const float> rgb, uint32_t width,
                                        uint32_t height);
    [[nodiscard]] Result<FloatRgbImage> ReadPfm(const std::filesystem::path& path);

    // NVIDIA FLIP（LDR-FLIP）の誤差の平均（0〜1）。a が参照、b が比べる画像で、どちらも RGBA8 の
    // sRGB（出力エンコードのあと）。A は使わない。 観察の条件は FLIP の既定（視距離 0.7 m、幅 0.7 m で 3840
    // 画素のモニタ、約 67 ppd）。大きさが合わないのは呼び出し側のバグなので、Check で止める。
    [[nodiscard]] double ComputeFlipMean(std::span<const uint8_t> a, std::span<const uint8_t> b, uint32_t width,
                                         uint32_t height);
}

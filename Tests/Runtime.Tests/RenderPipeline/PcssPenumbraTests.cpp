#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageFile.h"
#include "Common/ChildProcess.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"

namespace
{
    // test_pcss のカメラ（x = 2.5、高さ 8 m、真下向き、縦の視野角 30°、640×360）で、地面の x [m] が写る列。
    // 影は +x へ伸び、縁は横の線になる（画像の上が +z）。
    constexpr uint32_t WIDTH = 640;
    constexpr uint32_t HEIGHT = 360;
    constexpr float CAMERA_X = 2.5f;
    // 8 × tan(15°) × 640 / 360。
    constexpr float HALF_WIDTH_METERS = 3.8110f;
    // 影の帯（z = ±0.1 m）を挟んで、日向まで入る行の範囲（中央 ±0.75 m 相当）。
    constexpr uint32_t ROW_HALF_RANGE = 63;
    // 半影を数える列の数（隣り合う列の平均にして、1 列の揺れを減らす）。
    constexpr uint32_t COLUMN_COUNT = 5;

    uint32_t ColumnOf(float ground_x)
    {
        const float offset = (ground_x - CAMERA_X) / HALF_WIDTH_METERS * (WIDTH * 0.5f);
        return static_cast<uint32_t>(WIDTH * 0.5f + offset);
    }

    float Luminance(const SDEngine::Asset::LoadedImage& image, uint32_t x, uint32_t y)
    {
        const uint8_t* pixel = &image.pixels[(static_cast<size_t>(y) * image.width + x) * 4];
        return 0.2126f * pixel[0] + 0.7152f * pixel[1] + 0.0722f * pixel[2];
    }

    // 列 column の、影の帯を横切る行で、影の中（最小）と日向（最大）の輝度の 10%〜90% にある画素を数える。
    uint32_t CountPenumbraPixels(const SDEngine::Asset::LoadedImage& image, uint32_t column)
    {
        const uint32_t first = HEIGHT / 2 - ROW_HALF_RANGE;
        const uint32_t last = HEIGHT / 2 + ROW_HALF_RANGE;
        float darkest = 255.0f;
        float brightest = 0.0f;
        for (uint32_t y = first; y <= last; ++y)
        {
            darkest = std::min(darkest, Luminance(image, column, y));
            brightest = std::max(brightest, Luminance(image, column, y));
        }
        const float low = darkest + (brightest - darkest) * 0.1f;
        const float high = darkest + (brightest - darkest) * 0.9f;
        uint32_t count = 0;
        for (uint32_t y = first; y <= last; ++y)
        {
            const float value = Luminance(image, column, y);
            count += value > low && value < high ? 1 : 0;
        }
        return count;
    }

    // 地面の x を中心にした COLUMN_COUNT 列の半影の画素の平均。
    float AveragePenumbraPixels(const SDEngine::Asset::LoadedImage& image, float ground_x)
    {
        const uint32_t center = ColumnOf(ground_x);
        uint32_t total = 0;
        for (uint32_t index = 0; index < COLUMN_COUNT; ++index)
        {
            total += CountPenumbraPixels(image, center - COLUMN_COUNT / 2 + index);
        }
        return static_cast<float>(total) / COLUMN_COUNT;
    }
}

// PCSS (b)。test_pcss を Pcss.renderpipeline で描いて出力を読み戻す。柱の根元から 0.5 m と 4 m の位置で、
// 影の縁を横切る列の画素の輝度を取り、影の中と日向の輝度の 10%〜90% にある画素を半影として数える。
// 遮蔽物から遠い 4 m のほうが、半影が広い。
TEST_CASE("PCSS penumbra is wider far from the pillar base than near it")
{
    using namespace SDEngine;
    const std::filesystem::path runtime_exe = Tests::RuntimeExePath();
    REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                    "Runtime.exe がまだビルドされていない: " << runtime_exe.string());
    const std::filesystem::path png_path = Tests::MakeTemporaryDirectory() / "test_pcss.png";
    const std::filesystem::path asset_path =
        Tests::FindRepositoryRoot() / "Tests" / "Data" / "RenderPipeline" / "Pcss.renderpipeline";
    const std::vector<std::string> arguments = {"--scene",           "test_pcss",       "--render-pipeline-asset",
                                                asset_path.string(), "--capture",       png_path.string(),
                                                "--debug-layer",     "--gpu-validation"};
    const auto result = Tests::RunChildProcess(runtime_exe, arguments);
    INFO(result.output);
    REQUIRE(result.exit_code == 0);

    const auto image = Asset::LoadImagePng(png_path);
    REQUIRE(image.has_value());
    REQUIRE(image->width == WIDTH);
    REQUIRE(image->height == HEIGHT);

    const float near_pixels = AveragePenumbraPixels(*image, 0.5f);
    const float far_pixels = AveragePenumbraPixels(*image, 4.0f);
    LogInfo(std::format("pcss penumbra near_pixels={} far_pixels={}", near_pixels, far_pixels));
    MESSAGE("半影の画素（根元から 0.5 m）: " << near_pixels << "、（4 m）: " << far_pixels);
    CHECK(far_pixels > near_pixels);
}

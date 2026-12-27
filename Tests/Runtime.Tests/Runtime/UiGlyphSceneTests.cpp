#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageFile.h"
#include "Common/ChildProcess.h"
#include "Common/TestFiles.h"

namespace
{
    constexpr uint32_t SAMPLE_WIDTH = 960;
    constexpr uint32_t SAMPLE_HEIGHT = 540;
    constexpr uint32_t HALF_WIDTH = 480;
    constexpr uint32_t TIMEOUT_MILLISECONDS = 120000;

    // 字の見本を path に撮る。
    SDEngine::Asset::LoadedImage CaptureSample(const std::filesystem::path& path)
    {
        const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
        REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                        "Runtime.exe がまだビルドされていない: " << runtime_exe.string());
        const std::vector<std::string> arguments = {"--scene", "test_ui_glyphs", "--capture", path.string()};
        const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments, TIMEOUT_MILLISECONDS);
        INFO(result.output);
        REQUIRE(result.exit_code == 0);
        CHECK(result.output.find("Debug Layer: エラー 0、警告 0") != std::string::npos);
        auto image = SDEngine::Asset::LoadImagePng(path);
        REQUIRE(image.has_value());
        return std::move(*image);
    }
}

TEST_CASE("the glyph sample is identical in two runs")
{
    const std::filesystem::path directory = SDEngine::Tests::MakeTemporaryDirectory();
    const SDEngine::Asset::LoadedImage first = CaptureSample(directory / "glyph_sample_1.png");
    const SDEngine::Asset::LoadedImage second = CaptureSample(directory / "glyph_sample_2.png");
    REQUIRE(first.width == SAMPLE_WIDTH);
    REQUIRE(first.height == SAMPLE_HEIGHT);
    CHECK(second.width == first.width);
    CHECK(second.height == first.height);
    CHECK(first.pixels == second.pixels);

    // 片方に何も描かない実装と、字を四角で塗りつぶす実装を見つける。
    // 輪郭から求めた値は、暗い画素が約 13300、明るい画素が約 25200。範囲は、その約 1/2 から 2 倍。
    uint32_t dark_on_white = 0;
    uint32_t bright_on_black = 0;
    for (uint32_t y = 0; y < SAMPLE_HEIGHT; ++y)
    {
        for (uint32_t x = 0; x < SAMPLE_WIDTH; ++x)
        {
            const uint8_t red = first.pixels[(static_cast<size_t>(y) * SAMPLE_WIDTH + x) * 4];
            if (x < HALF_WIDTH)
            {
                dark_on_white += red < 128 ? 1 : 0;
            }
            else
            {
                bright_on_black += red > 127 ? 1 : 0;
            }
        }
    }
    CHECK(dark_on_white >= 6000);
    CHECK(dark_on_white <= 27000);
    CHECK(bright_on_black >= 12000);
    CHECK(bright_on_black <= 50000);
}

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#define STB_IMAGE_IMPLEMENTATION
#include <tool/stb_image.h>

#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Core/ImageCompare.h"

namespace
{
    struct LoadedImage
    {
        std::vector<uint8_t> pixels;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // FLIP のリポジトリの PNG を RGBA8 で読む（stb_image は FLIP のツールに同梱のもの）。
    LoadedImage LoadFlipImage(const char* name)
    {
        const std::string path = (SDEngine::Tests::FindRepositoryRoot() / "External/flip/images" / name).string();
        int width = 0;
        int height = 0;
        int channels = 0;
        stbi_uc* data = stbi_load(path.c_str(), &width, &height, &channels, 4);
        REQUIRE_MESSAGE(data != nullptr, path);
        LoadedImage image;
        image.width = static_cast<uint32_t>(width);
        image.height = static_cast<uint32_t>(height);
        image.pixels.assign(data, data + static_cast<size_t>(width) * height * 4);
        stbi_image_free(data);
        return image;
    }
}

TEST_CASE("FLIP mean matches the reference implementation")
{
    std::ifstream file(SDEngine::Tests::TestDataPath("Flip/expected.json"));
    REQUIRE(file.is_open());
    const nlohmann::json expected = nlohmann::json::parse(file);

    const LoadedImage reference = LoadFlipImage("reference.png");
    const LoadedImage test = LoadFlipImage("test.png");
    REQUIRE(reference.width == test.width);
    REQUIRE(reference.height == test.height);

    const double mean = SDEngine::ComputeFlipMean(reference.pixels, test.pixels, reference.width, reference.height);
    CHECK(std::abs(mean - expected.at("mean").get<double>()) <= 1e-4);
    CHECK(SDEngine::ComputeFlipMean(reference.pixels, reference.pixels, reference.width, reference.height) == 0.0);
}

// 誤差の計算。GPU を使わない。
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

// 相対平均誤差（FR-GI-02）: Σ|a − b| / Σ|b|。
TEST_CASE("relative mean error is the sum of absolute differences over the sum of the reference")
{
    const std::vector<float> a = {1.0f, 2.0f, 3.0f, 4.0f};
    const std::vector<float> b = {1.0f, 1.0f, 5.0f, 3.0f};
    CHECK(SDEngine::ComputeRelativeMeanError(a, b) == doctest::Approx(0.4));
    CHECK(SDEngine::ComputeRelativeMeanError(b, b) == 0.0);
}

// PFM（32bit float の RGB）の読み書き（FR-GI-02）。
TEST_CASE("a float image survives a PFM round trip")
{
    const std::vector<float> rgb = {0.0f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, -1.0f, 1e-6f, 1e6f, 3.0f, 5.0f, 7.0f};
    const auto path = std::filesystem::temp_directory_path() / "sd_image_compare_test.pfm";
    REQUIRE(SDEngine::WritePfm(path, rgb, 2, 2).has_value());
    const auto image = SDEngine::ReadPfm(path);
    std::filesystem::remove(path);
    REQUIRE(image.has_value());
    CHECK(image->width == 2);
    CHECK(image->height == 2);
    CHECK(image->rgb == rgb);
}

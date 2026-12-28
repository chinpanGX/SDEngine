#include <cstdint>
#include <filesystem>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageFile.h"
#include "Asset/TextureImporter.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"

namespace
{
    using SDEngine::Asset::ColorSpace;
    using SDEngine::Asset::ImportTexture;
    using SDEngine::Asset::TextureFormat;
    using SDEngine::Tests::TestDataPath;
}

// 画素の値は Tests/Data/Textures/Make-TestTextures.ps1 と同じ式。
TEST_CASE("a PNG with known pixels is loaded with the same values")
{
    const auto image = ImportTexture(TestDataPath("Textures/known_2x2.png"), ColorSpace::Srgb);
    REQUIRE(image.has_value());
    CHECK(image->width == 2);
    CHECK(image->height == 2);
    // sRGB は _SRGB の形式。
    CHECK(image->format == TextureFormat::Rgba8UnormSrgb);
    REQUIRE(image->mips.size() == 1);
    CHECK(image->mips[0].pixels ==
          std::vector<uint8_t>{255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255});
}

TEST_CASE("the same PNG loaded as linear uses the UNORM format")
{
    const auto srgb = ImportTexture(TestDataPath("Textures/known_2x2.png"), ColorSpace::Srgb);
    const auto linear = ImportTexture(TestDataPath("Textures/known_2x2.png"), ColorSpace::Linear);
    REQUIRE(srgb.has_value());
    REQUIRE(linear.has_value());
    CHECK(linear->format == TextureFormat::Rgba8Unorm);
    REQUIRE(linear->mips.size() == 1);
    CHECK(linear->mips[0].pixels == srgb->mips[0].pixels);
}

TEST_CASE("a DDS with mips is loaded with every mip level")
{
    const auto image = ImportTexture(TestDataPath("Textures/known_4x4_mips.dds"), ColorSpace::Linear);
    REQUIRE(image.has_value());
    CHECK(image->width == 4);
    CHECK(image->height == 4);
    CHECK(image->format == TextureFormat::Rgba8Unorm);
    REQUIRE(image->mips.size() == 3);

    std::vector<uint8_t> mip0;
    for (uint32_t y = 0; y < 4; ++y)
    {
        for (uint32_t x = 0; x < 4; ++x)
        {
            mip0.insert(mip0.end(), {static_cast<uint8_t>(x * 64), static_cast<uint8_t>(y * 64), 128, 255});
        }
    }
    std::vector<uint8_t> mip1;
    for (uint32_t y = 0; y < 2; ++y)
    {
        for (uint32_t x = 0; x < 2; ++x)
        {
            mip1.insert(mip1.end(), {static_cast<uint8_t>(x * 200), static_cast<uint8_t>(y * 200), 64, 255});
        }
    }
    CHECK(image->mips[0].width == 4);
    CHECK(image->mips[0].height == 4);
    CHECK(image->mips[0].pixels == mip0);
    CHECK(image->mips[1].width == 2);
    CHECK(image->mips[1].height == 2);
    CHECK(image->mips[1].pixels == mip1);
    CHECK(image->mips[2].width == 1);
    CHECK(image->mips[2].height == 1);
    CHECK(image->mips[2].pixels == std::vector<uint8_t>{10, 20, 30, 255});
}

TEST_CASE("loading a missing file returns an error instead of throwing")
{
    CHECK_FALSE(ImportTexture("does_not_exist.png", ColorSpace::Srgb).has_value());
    CHECK_FALSE(ImportTexture("does_not_exist.dds", ColorSpace::Srgb).has_value());
}

TEST_CASE("texture import: size is read without pixels")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const std::filesystem::path png = directory.GetPath() / "size_64x32.png";
    const std::vector<uint8_t> pixels(64 * 32 * 4, 255);
    REQUIRE(SDEngine::Asset::SaveImagePng(png, pixels, 64, 32).has_value());
    const std::filesystem::path broken = directory.GetPath() / "broken.png";
    SDEngine::Tests::WriteTextFile(broken, "not a png");

    const auto png_size = SDEngine::Asset::ReadTextureSize(png.string());
    REQUIRE(png_size.has_value());
    CHECK(png_size->width == 64);
    CHECK(png_size->height == 32);

    const auto dds_size = SDEngine::Asset::ReadTextureSize(TestDataPath("Textures/known_4x4_mips.dds"));
    REQUIRE(dds_size.has_value());
    CHECK(dds_size->width == 4);
    CHECK(dds_size->height == 4);

    CHECK_FALSE(SDEngine::Asset::ReadTextureSize(broken.string()).has_value());
    CHECK_FALSE(SDEngine::Asset::ReadTextureSize("does_not_exist.png").has_value());
    CHECK_FALSE(SDEngine::Asset::ReadTextureSize("does_not_exist.dds").has_value());
}

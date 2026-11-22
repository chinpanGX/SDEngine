#pragma once
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>
#include "Core/Result.h"

namespace SDEngine::Asset
{
    struct LoadedImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        // 上の行から詰めた RGBA8。
        std::vector<uint8_t> pixels;
    };

    [[nodiscard]] Result<void> SaveImagePng(const std::filesystem::path& path, std::span<const uint8_t> pixels,
                                            uint32_t width, uint32_t height);
    [[nodiscard]] Result<LoadedImage> LoadImagePng(const std::filesystem::path& path);
}

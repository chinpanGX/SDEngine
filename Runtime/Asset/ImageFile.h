#pragma once
#include <cstdint>
#include <filesystem>
#include <span>
#include "Core/Result.h"

namespace SDEngine::Asset
{
    [[nodiscard]] Result<void> SaveImagePng(const std::filesystem::path& path, std::span<const uint8_t> pixels,
                                            uint32_t width, uint32_t height);
}

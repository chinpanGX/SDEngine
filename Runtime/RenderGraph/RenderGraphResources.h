#pragma once

#include <array>
#include <cstdint>

#include "RenderHardwareInterface/Format.h"

namespace SDEngine::RenderGraph
{
    // グラフの中のリソースの番号。既定の値は、まだ何も指さない。
    struct TextureHandle
    {
        static constexpr uint32_t INVALID_INDEX = 0xFFFFFFFFu;

        uint32_t index = INVALID_INDEX;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return this->index != INVALID_INDEX;
        }
        [[nodiscard]] bool operator==(const TextureHandle&) const noexcept = default;
    };

    struct TextureDesc
    {
        uint32_t width = 0;
        uint32_t height = 0;
        RenderHardwareInterface::Format format = RenderHardwareInterface::Format::Rgba8Unorm;
        std::array<float, 4> clear_color = {0.0f, 0.0f, 0.0f, 1.0f};

        [[nodiscard]] bool operator==(const TextureDesc&) const noexcept = default;
    };

    // 最初と最後の状態は、状態の型を作る FR-RG-02 で足す。
    struct ImportedTextureDesc
    {
        uint32_t width = 0;
        uint32_t height = 0;
        RenderHardwareInterface::Format format = RenderHardwareInterface::Format::Rgba8Unorm;
    };
}

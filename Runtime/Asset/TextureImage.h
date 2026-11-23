#pragma once

#include <cstdint>
#include <vector>

namespace SDEngine::Asset
{
    enum class ColorSpace : uint32_t
    {
        Srgb,
        Linear,
    };

    // GPU の形式（RenderHardwareInterface::Format）とは別の型にする。Asset は RenderHardwareInterface を参照しない。
    enum class TextureFormat : uint32_t
    {
        Rgba8Unorm,
        Rgba8UnormSrgb,
    };

    struct TextureMip
    {
        uint32_t width = 0;
        uint32_t height = 0;
        // 上の行から詰めた RGBA8。
        std::vector<uint8_t> pixels;
    };

    // CPU の画素。GPU への転送は RenderPipeline が行う（D-ENG-53）。mips[0] が最も大きい段。
    struct TextureImage
    {
        TextureFormat format = TextureFormat::Rgba8Unorm;
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<TextureMip> mips;
    };
}

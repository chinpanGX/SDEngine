#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/TextureImage.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::Tests
{
    // 既知の模様の画素（RGBA8）。x と y から決まるので、読み戻した画素と式で比べられる。
    [[nodiscard]] inline std::array<uint8_t, 4> PatternPixel(uint32_t x, uint32_t y)
    {
        return {static_cast<uint8_t>(x * 7 + y * 3), static_cast<uint8_t>(x ^ y), static_cast<uint8_t>(x * 5 + 40),
                255};
    }

    [[nodiscard]] inline std::vector<uint8_t> MakePatternPixels(uint32_t width, uint32_t height)
    {
        std::vector<uint8_t> pixels;
        pixels.reserve(static_cast<size_t>(width) * height * 4);
        for (uint32_t y = 0; y < height; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                const auto pixel = PatternPixel(x, y);
                pixels.insert(pixels.end(), pixel.begin(), pixel.end());
            }
        }
        return pixels;
    }

    [[nodiscard]] inline Asset::TextureImage MakePatternImage(uint32_t width, uint32_t height)
    {
        Asset::TextureImage image;
        image.format = Asset::TextureFormat::Rgba8Unorm;
        image.width = width;
        image.height = height;
        image.mips.push_back({.width = width, .height = height, .pixels = MakePatternPixels(width, height)});
        return image;
    }

    // TexturedQuad.hlsl で、bindless のテクスチャを描先いっぱいに描いて読み戻す。heap にサンプラを作ってから使う。
    // device、heap より先に壊す。
    class TexturedQuadRenderer
    {
      public:
        TexturedQuadRenderer(SDEngine::RenderHardwareInterface::Device& device, uint32_t size_in) : size(size_in)
        {
            namespace Rhi = SDEngine::RenderHardwareInterface;
            const auto directory = Rhi::GetShaderDirectory();
            REQUIRE(directory.has_value());
            Rhi::ShaderCompiler compiler;
            const auto vertex = compiler.Compile(*directory / "TexturedQuad.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const auto pixel = compiler.Compile(*directory / "TexturedQuad.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex)
            {
                MESSAGE(vertex.error().message);
            }
            if (!pixel)
            {
                MESSAGE(pixel.error().message);
            }
            REQUIRE(vertex.has_value());
            REQUIRE(pixel.has_value());
            auto created_root = Rhi::RootSignature::Create(device);
            REQUIRE(created_root.has_value());
            this->root = std::move(*created_root);
            auto created_pipeline =
                Rhi::GraphicsPipelineState::Create(device, *this->root, *vertex, *pixel, Rhi::Format::Rgba8Unorm);
            REQUIRE(created_pipeline.has_value());
            this->pipeline = std::move(*created_pipeline);
            auto created_target =
                Rhi::Texture::CreateRenderTarget(device, size_in, size_in, Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
            REQUIRE(created_target.has_value());
            this->target = std::move(*created_target);
            auto created_readback = Rhi::ReadbackBuffer::Create(device, *this->target);
            REQUIRE(created_readback.has_value());
            this->readback = std::move(*created_readback);
        }

        // クリアして、四角形を描き、読み戻しの命令まで記録する。
        void Record(SDEngine::RenderHardwareInterface::CommandList& commands,
                    const SDEngine::RenderHardwareInterface::DescriptorHeap& heap, uint32_t texture_index,
                    uint32_t sampler_index)
        {
            std::array<uint32_t, SDEngine::RenderHardwareInterface::RootSignature::CONSTANT_COUNT> constants = {};
            constants[0] = texture_index;
            constants[1] = sampler_index;
            commands.ClearRenderTarget(*this->target, CLEAR_COLOR);
            commands.SetDescriptorHeaps(heap);
            commands.SetPipeline(*this->root, *this->pipeline, *this->target);
            commands.SetRootConstants(std::span<const uint32_t>(constants));
            commands.SetViewportAndScissor(this->size, this->size);
            commands.Draw(6);
            commands.CopyTextureToReadback(*this->target, *this->readback);
        }

        // 実行を GPU が終えてから呼ぶ。
        [[nodiscard]] std::vector<uint8_t> Read() const
        {
            auto pixels = this->readback->Read();
            REQUIRE(pixels.has_value());
            return std::move(*pixels);
        }

        [[nodiscard]] uint32_t GetSize() const noexcept
        {
            return this->size;
        }

      private:
        static constexpr std::array<float, 4> CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};

        uint32_t size = 0;
        std::unique_ptr<SDEngine::RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<SDEngine::RenderHardwareInterface::GraphicsPipelineState> pipeline;
        std::unique_ptr<SDEngine::RenderHardwareInterface::Texture> target;
        std::unique_ptr<SDEngine::RenderHardwareInterface::ReadbackBuffer> readback;
    };
}

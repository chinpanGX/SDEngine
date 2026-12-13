#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::Tests
{
    // Triangle.hlsl と同じ頂点の置き方で、ピクセルの色だけを pixel_color（HLSL の式）にしたシェーダ。
    [[nodiscard]] inline std::string MakeColorShader(std::string_view pixel_color)
    {
        std::string source = "struct Vertex { float4 position; float4 color; };\n"
                             "cbuffer Triangle : register(b0) { Vertex vertices[3]; };\n"
                             "struct Interpolants { float4 position : SV_Position; float4 color : COLOR0; };\n"
                             "Interpolants VSMain(uint id : SV_VertexID)\n"
                             "{\n"
                             "    Interpolants output;\n"
                             "    output.position = vertices[id].position;\n"
                             "    output.color = vertices[id].color;\n"
                             "    return output;\n"
                             "}\n"
                             "float4 PSMain(Interpolants input) : SV_Target\n"
                             "{\n"
                             "    return ";
        source += pixel_color;
        source += ";\n}\n";
        return source;
    }

    // 三角形の重心の画素に出る色を読み戻して確かめるための、描画先とコマンドリスト。
    class ColorProbe
    {
      public:
        static constexpr uint32_t SIZE = 256;

        ColorProbe()
        {
            using SDEngine::RenderHardwareInterface::CommandList;
            using SDEngine::RenderHardwareInterface::DescriptorHeap;
            using SDEngine::RenderHardwareInterface::Device;
            using SDEngine::RenderHardwareInterface::Format;
            using SDEngine::RenderHardwareInterface::ReadbackBuffer;
            using SDEngine::RenderHardwareInterface::RootSignature;
            using SDEngine::RenderHardwareInterface::Texture;
            auto created_device = Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = false});
            REQUIRE(created_device.has_value());
            this->device = std::move(*created_device);
            auto created_heap = DescriptorHeap::Create(*this->device);
            REQUIRE(created_heap.has_value());
            this->heap = std::move(*created_heap);
            auto created_root = RootSignature::Create(*this->device);
            REQUIRE(created_root.has_value());
            this->root = std::move(*created_root);
            constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
            auto created_target =
                Texture::CreateRenderTarget(*this->device, SIZE, SIZE, Format::Rgba8Unorm, CLEAR_COLOR);
            REQUIRE(created_target.has_value());
            this->target = std::move(*created_target);
            auto created_readback = ReadbackBuffer::Create(*this->device, *this->target);
            REQUIRE(created_readback.has_value());
            this->readback = std::move(*created_readback);
            auto created_commands = CommandList::Create(*this->device);
            REQUIRE(created_commands.has_value());
            this->commands = std::move(*created_commands);
        }

        ~ColorProbe()
        {
            // 破棄の前に GPU の作業を終え、個々のテストが書き忘れても Debug Layer のエラーと警告を見逃さない。
            if (this->device)
            {
                (void)this->device->WaitForIdle();
                CHECK(this->device->GetDebugMessageCount() == 0);
            }
        }
        ColorProbe(const ColorProbe&) = delete;
        ColorProbe& operator=(const ColorProbe&) = delete;

        // pipeline で三角形を描き、実行して、重心の画素（RGBA）を返す。
        [[nodiscard]] std::array<int32_t, 4> Draw(
            const SDEngine::RenderHardwareInterface::GraphicsPipelineState& pipeline)
        {
            // 位置と RGBA の順。TriangleTests.cpp と同じ三角形。
            constexpr std::array<float, 24> VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                        0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};
            constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
            REQUIRE(this->commands->Begin().has_value());
            this->commands->ClearRenderTarget(*this->target, CLEAR_COLOR);
            this->commands->SetDescriptorHeaps(*this->heap);
            this->commands->SetPipeline(*this->root, pipeline, *this->target);
            this->commands->SetRootConstants(VERTICES);
            this->commands->SetViewportAndScissor(SIZE, SIZE);
            this->commands->Draw(3);
            this->commands->CopyTextureToReadback(*this->target, *this->readback);
            REQUIRE(this->commands->End().has_value());
            REQUIRE(this->device->ExecuteAndWait(*this->commands).has_value());
            this->last_submit_time = std::chrono::system_clock::now();
            const auto pixels = this->readback->Read();
            REQUIRE(pixels.has_value());
            const uint64_t offset = 4ull * (106ull * SIZE + 128ull);
            return {(*pixels)[offset], (*pixels)[offset + 1], (*pixels)[offset + 2], (*pixels)[offset + 3]};
        }

        [[nodiscard]] SDEngine::RenderHardwareInterface::Device& GetDevice() noexcept
        {
            return *this->device;
        }
        [[nodiscard]] const SDEngine::RenderHardwareInterface::RootSignature& GetRoot() const noexcept
        {
            return *this->root;
        }
        // 直前の Draw で、コマンドを GPU に出し終えた時刻。
        [[nodiscard]] std::chrono::system_clock::time_point GetLastSubmitTime() const noexcept
        {
            return this->last_submit_time;
        }

      private:
        // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
        std::unique_ptr<SDEngine::RenderHardwareInterface::Device> device;
        std::unique_ptr<SDEngine::RenderHardwareInterface::DescriptorHeap> heap;
        std::unique_ptr<SDEngine::RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<SDEngine::RenderHardwareInterface::Texture> target;
        std::unique_ptr<SDEngine::RenderHardwareInterface::ReadbackBuffer> readback;
        std::unique_ptr<SDEngine::RenderHardwareInterface::CommandList> commands;
        std::chrono::system_clock::time_point last_submit_time;
    };

    // 画素が (red, green, blue) を 255 倍した値から ±1 以内か。
    [[nodiscard]] inline bool IsColor(const std::array<int32_t, 4>& pixel, int32_t red, int32_t green, int32_t blue)
    {
        return std::abs(pixel[0] - red) <= 1 && std::abs(pixel[1] - green) <= 1 && std::abs(pixel[2] - blue) <= 1;
    }
}

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <ranges>
#include <span>

#include <doctest/doctest.h>

#include "Asset/ImageFile.h"
#include "Common/ReferenceRasterizer.h"
#include "Common/Tolerances.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"

namespace
{
    using SDEngine::Tests::Point;

    bool IsClearColor(std::span<const uint8_t> pixel, std::span<const int32_t> clear, double tolerance)
    {
        for (const auto& [index, value] : std::views::enumerate(pixel))
        {
            if (std::abs(static_cast<int32_t>(value) - clear[static_cast<uint32_t>(index)]) > tolerance)
            {
                return false;
            }
        }
        return true;
    }

    double DistanceToSegment(Point p, Point a, Point b)
    {
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
        return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
    }
}

// 受け入れ条件 1〜4（FR-RHI-02）。許容値は Tests/tolerances.json から引く（FR-TST-05）。
TEST_CASE("a triangle with known vertex colors matches the reference")
{
    using SDEngine::RenderHardwareInterface::CommandList;
    using SDEngine::RenderHardwareInterface::DescriptorHeap;
    using SDEngine::RenderHardwareInterface::Device;
    using SDEngine::RenderHardwareInterface::Format;
    using SDEngine::RenderHardwareInterface::GetShaderDirectory;
    using SDEngine::RenderHardwareInterface::GraphicsPipelineState;
    using SDEngine::RenderHardwareInterface::ReadbackBuffer;
    using SDEngine::RenderHardwareInterface::RootSignature;
    using SDEngine::RenderHardwareInterface::ShaderCompiler;
    using SDEngine::RenderHardwareInterface::ShaderStage;
    using SDEngine::RenderHardwareInterface::Texture;
    constexpr uint32_t SIZE = 256;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    // round(c × 255)。0.5 × 255 は丸めの境目で GPU は 127 を返すので、クリア色かは 40_検証 §3.7 のクリア色の許容値 ±1/255 で見る。
    constexpr std::array<int32_t, 4> CLEAR_BYTES = {64, 128, 191, 255};
    const double clear_tolerance = SDEngine::Tests::GetTolerance("clear_color.channel_error");
    const double centroid_tolerance = SDEngine::Tests::GetTolerance("triangle.centroid_color_error");
    const double covered_ratio_tolerance = SDEngine::Tests::GetTolerance("triangle.covered_pixel_ratio");
    constexpr Point A{32, 32}, B{224, 64}, C{128, 224};
    // 上から下へ増える画素座標をクリップ座標へ変換した値。各頂点は位置と RGBA の順。
    constexpr std::array<float, 24> VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};

    const auto device = Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    const auto directory = GetShaderDirectory();
    REQUIRE(directory.has_value());
    ShaderCompiler compiler;
    const auto vertex = compiler.Compile(*directory / "Triangle.hlsl", "VSMain", ShaderStage::Vertex);
    const auto pixel = compiler.Compile(*directory / "Triangle.hlsl", "PSMain", ShaderStage::Pixel);
    REQUIRE(vertex.has_value());
    REQUIRE(pixel.has_value());
    const auto heap = DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    const auto root = RootSignature::Create(**device);
    REQUIRE(root.has_value());
    const auto pipeline = GraphicsPipelineState::Create(**device, **root, *vertex, *pixel, Format::Rgba8Unorm);
    REQUIRE(pipeline.has_value());
    const auto target = Texture::CreateRenderTarget(**device, SIZE, SIZE, Format::Rgba8Unorm, CLEAR_COLOR);
    REQUIRE(target.has_value());
    const auto readback = ReadbackBuffer::Create(**device, **target);
    REQUIRE(readback.has_value());
    const auto commands = CommandList::Create(**device);
    REQUIRE(commands.has_value());
    REQUIRE((*commands)->Begin().has_value());
    (*commands)->ClearRenderTarget(**target, CLEAR_COLOR);
    (*commands)->SetDescriptorHeaps(**heap);
    (*commands)->SetPipeline(**root, **pipeline, **target);
    (*commands)->SetRootConstants(VERTICES);
    (*commands)->SetViewportAndScissor(SIZE, SIZE);
    (*commands)->Draw(3);
    (*commands)->CopyTextureToReadback(**target, **readback);
    REQUIRE((*commands)->End().has_value());
    REQUIRE((*device)->ExecuteAndWait(**commands).has_value());
    const auto pixels = (*readback)->Read();
    REQUIRE(pixels.has_value());
    REQUIRE(pixels->size() == SIZE * SIZE * 4);

    constexpr std::array<int32_t, 4> CENTROID = {85, 85, 85, 255};
    for (uint32_t channel = 0; channel < CENTROID.size(); ++channel)
    {
        REQUIRE(std::abs((*pixels)[4 * (106 * SIZE + 128) + channel] - CENTROID[channel]) <= centroid_tolerance);
    }
    uint32_t covered = 0;
    uint32_t outside_errors = 0;
    for (uint32_t y = 0; y < SIZE; ++y)
    {
        for (uint32_t x = 0; x < SIZE; ++x)
        {
            if (IsClearColor(std::span(*pixels).subspan(4 * (y * SIZE + x), 4), CLEAR_BYTES, clear_tolerance))
            {
                continue;
            }
            ++covered;
            const Point center{x + 0.5, y + 0.5};
            if (!SDEngine::Tests::IsCovered(A, B, C, x, y) &&
                std::min({DistanceToSegment(center, A, B), DistanceToSegment(center, B, C),
                          DistanceToSegment(center, C, A)}) >= 1.0)
            {
                ++outside_errors;
            }
        }
    }
    const auto reference = SDEngine::Tests::CountCoveredPixels(A, B, C, SIZE, SIZE);
    REQUIRE(outside_errors == 0);
    REQUIRE(std::abs(static_cast<double>(covered) - reference) <= reference * covered_ratio_tolerance);
    REQUIRE((*device)->GetDebugMessageCount() == 0);

    const auto candidate = std::filesystem::path(SDENGINE_TESTS_DIR) / "Images" / "test_triangle.png";
    if (!std::filesystem::exists(candidate))
    {
        std::filesystem::create_directories(candidate.parent_path());
        const auto saved = SDEngine::Asset::SaveImagePng(candidate, *pixels, SIZE, SIZE);
        INFO("SaveImagePng の HRESULT: ", std::format("{:#010x}", static_cast<uint32_t>(saved ? S_OK : saved.error())));
        REQUIRE(saved.has_value());
    }
    CHECK(std::filesystem::exists(candidate));
}

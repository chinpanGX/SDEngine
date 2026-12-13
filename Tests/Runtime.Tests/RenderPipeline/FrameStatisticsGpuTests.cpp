#include <array>
#include <cstdint>
#include <cstring>
#include <limits>

#include <doctest/doctest.h>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/FrameStatistics.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;

    // float の半精度の表現（0.5、+Inf、NaN だけを使う）。
    constexpr uint16_t HALF_HALF = 0x3800;
    constexpr uint16_t HALF_POSITIVE_INFINITY = 0x7C00;
    constexpr uint16_t HALF_NAN = 0x7E00;
}

// 4x4 の RGBA16F に NaN 1 画素、+Inf 1 画素、残り 0.5 を置くと、NaN と Inf を 1 ずつ数え、平均輝度は
// 残り 14 画素の輝度の和を全 16 画素で割った値になる。
TEST_CASE("frame statistics counts NaN and Inf pixels and averages the luminance of the rest")
{
    constexpr uint32_t SIZE = 4;
    const auto device = Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    const auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    const auto root = Rhi::RootSignature::Create(**device);
    REQUIRE(root.has_value());

    const auto texture = Rhi::Texture::Create(
        **device, {.width = SIZE, .height = SIZE, .mip_levels = 1, .format = Rhi::Format::Rgba16Float});
    REQUIRE(texture.has_value());
    const Rhi::CopyableFootprints footprints = (*texture)->GetCopyableFootprints();
    REQUIRE(footprints.subresources.size() == 1);
    const Rhi::SubresourceFootprint& footprint = footprints.subresources[0];

    std::array<uint16_t, size_t{SIZE} * SIZE * 4> pixels{};
    for (size_t i = 0; i < size_t{SIZE} * SIZE; ++i)
    {
        const uint16_t value = i == 5 ? HALF_NAN : i == 10 ? HALF_POSITIVE_INFINITY : HALF_HALF;
        pixels[i * 4] = value;
        pixels[i * 4 + 1] = value;
        pixels[i * 4 + 2] = value;
        pixels[i * 4 + 3] = HALF_HALF;
    }
    const auto upload =
        Rhi::Buffer::Create(**device, {.size_bytes = footprints.total_bytes, .heap = Rhi::BufferHeap::Upload});
    REQUIRE(upload.has_value());
    const std::span<std::byte> mapped = (*upload)->Map();
    REQUIRE(mapped.size() >= footprints.total_bytes);
    const auto* source = reinterpret_cast<const uint8_t*>(pixels.data());
    for (uint32_t row = 0; row < footprint.row_count; ++row)
    {
        std::memcpy(mapped.data() + footprint.offset + static_cast<uint64_t>(row) * footprint.row_pitch,
                    source + static_cast<uint64_t>(row) * footprint.row_bytes, footprint.row_bytes);
    }
    REQUIRE((*texture)->CreateSrv(**heap).has_value());

    auto statistics = SDEngine::RenderPipeline::FrameStatistics::Create(**device, **heap, **root);
    REQUIRE(statistics.has_value());

    const auto commands = Rhi::CommandList::Create(**device);
    REQUIRE(commands.has_value());
    REQUIRE((*commands)->Begin().has_value());
    (*commands)->CopyBufferToTexture(**upload, 0, **texture, 0, footprint);
    (*commands)->TransitionToShaderResource(**texture);
    (*commands)->SetDescriptorHeaps(**heap);
    (*statistics)->Record(**commands, **root, (*texture)->GetSrvIndex(), SIZE, SIZE);
    REQUIRE((*commands)->End().has_value());
    REQUIRE((*device)->ExecuteAndWait(**commands).has_value());

    const auto result = (*statistics)->Read();
    REQUIRE(result.has_value());
    CHECK(result->nan_count == 1);
    CHECK(result->inf_count == 1);
    CHECK(result->mean_luminance == doctest::Approx(0.5f * 14.0f / 16.0f).epsilon(1e-5));
    CHECK((*device)->GetDebugMessageCount() == 0);
}

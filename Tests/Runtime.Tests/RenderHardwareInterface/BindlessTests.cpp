#include <cstdint>
#include <cstring>

#include <doctest/doctest.h>

#include "Common/TexturedQuadRenderer.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/Texture.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
}

// Bindless の確認の土台。点のサンプラで 1 画素ずつ写すので、結果は決定的。
TEST_CASE("a texture read through ResourceDescriptorHeap is copied exactly to the render target")
{
    constexpr uint32_t SIZE = 64;
    const auto device = Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    const auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    Rhi::CreateDefaultSamplers(**device, **heap);

    const auto texture = Rhi::Texture::Create(**device, {.width = SIZE, .height = SIZE, .mip_levels = 1});
    REQUIRE(texture.has_value());
    const Rhi::CopyableFootprints footprints = (*texture)->GetCopyableFootprints();
    REQUIRE(footprints.subresources.size() == 1);
    const Rhi::SubresourceFootprint& footprint = footprints.subresources[0];
    CHECK(footprint.row_pitch % 256 == 0);

    const auto upload =
        Rhi::Buffer::Create(**device, {.size_bytes = footprints.total_bytes, .heap = Rhi::BufferHeap::Upload});
    REQUIRE(upload.has_value());
    const std::vector<uint8_t> expected = SDEngine::Tests::MakePatternPixels(SIZE, SIZE);
    const std::span<std::byte> mapped = (*upload)->Map();
    REQUIRE(mapped.size() >= footprints.total_bytes);
    for (uint32_t row = 0; row < footprint.row_count; ++row)
    {
        std::memcpy(mapped.data() + footprint.offset + static_cast<uint64_t>(row) * footprint.row_pitch,
                    expected.data() + static_cast<uint64_t>(row) * footprint.row_bytes, footprint.row_bytes);
    }
    REQUIRE((*texture)->CreateSrv(**heap).has_value());

    SDEngine::Tests::TexturedQuadRenderer renderer(**device, SIZE);
    const auto commands = Rhi::CommandList::Create(**device);
    REQUIRE(commands.has_value());
    REQUIRE((*commands)->Begin().has_value());
    (*commands)->CopyBufferToTexture(**upload, 0, **texture, 0, footprint);
    (*commands)->TransitionToShaderResource(**texture);
    renderer.Record(**commands, **heap, (*texture)->GetSrvIndex(), Rhi::POINT_SAMPLER_INDEX);
    REQUIRE((*commands)->End().has_value());
    REQUIRE((*device)->ExecuteAndWait(**commands).has_value());

    const std::vector<uint8_t> pixels = renderer.Read();
    REQUIRE(pixels.size() == expected.size());
    CHECK(pixels == expected);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("a texture with mips reports one copyable footprint per mip in order")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto texture = Rhi::Texture::Create(**device, {.width = 64, .height = 32, .mip_levels = 3});
    REQUIRE(texture.has_value());
    const Rhi::CopyableFootprints footprints = (*texture)->GetCopyableFootprints();
    REQUIRE(footprints.subresources.size() == 3);
    CHECK(footprints.subresources[0].width == 64);
    CHECK(footprints.subresources[1].width == 32);
    CHECK(footprints.subresources[1].height == 16);
    CHECK(footprints.subresources[2].width == 16);
    for (const auto& subresource : footprints.subresources)
    {
        CHECK(subresource.offset % 512 == 0);
        CHECK(subresource.row_pitch % 256 == 0);
        CHECK(subresource.row_bytes == uint64_t{subresource.width} * 4);
    }
    CHECK(footprints.total_bytes >= footprints.subresources[2].offset);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("descriptor heap allocation returns distinct indices and reuses them only after the fence")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    const auto first = (*heap)->AllocateResourceIndex();
    const auto second = (*heap)->AllocateResourceIndex();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(*first != *second);
    (*heap)->FreeResourceIndex(*first, 1);
    (*heap)->ReclaimResourceIndices(0);
    CHECK((*heap)->GetLiveResourceIndexCount() == 2);
    (*heap)->ReclaimResourceIndices(1);
    CHECK((*heap)->GetLiveResourceIndexCount() == 1);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

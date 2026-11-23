#include <array>
#include <cstdint>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraphResources.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Texture.h"

// FR-DBG-05: エイリアスで減った量 = トランジェントの大きさの合計 − エイリアスに使ったヒープの大きさの合計（D-DBG-06）。
namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    namespace Rg = SDEngine::RenderGraph;

    // 1024 x 1024 の RGBA8（4 MiB 相当）。
    constexpr Rg::TextureDesc BIG = {.width = 1024, .height = 1024, .format = Rhi::Format::Rgba8Unorm};

    uint64_t SizeOf(Rhi::Device& device, const Rg::TextureDesc& desc)
    {
        return Rhi::Texture::GetRenderTargetAllocationInfo(device, desc.width, desc.height, desc.format).size;
    }
}

TEST_CASE("aliasing savings are the transient total minus the aliasing heap total")
{
    auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    auto pool = Rg::TransientResourcePool::Create(**device, **heap);
    REQUIRE(pool.has_value());

    const uint64_t one = SizeOf(**device, BIG);
    const std::array<Rg::TextureDesc, 2> descs = {BIG, BIG};

    SUBCASE("lifetimes that do not overlap share one range")
    {
        const std::array<Rg::TransientLifetime, 2> lifetimes = {Rg::TransientLifetime{.first = 0, .last = 1},
                                                                Rg::TransientLifetime{.first = 2, .last = 3}};
        REQUIRE((*pool)->Prepare(descs, lifetimes).has_value());
        // 合計 2 つ分 − ヒープ 1 つ分
        CHECK((*pool)->GetAliasingSavingsBytes() == one);
    }
    SUBCASE("lifetimes that overlap save nothing")
    {
        const std::array<Rg::TransientLifetime, 2> lifetimes = {Rg::TransientLifetime{.first = 0, .last = 2},
                                                                Rg::TransientLifetime{.first = 1, .last = 3}};
        REQUIRE((*pool)->Prepare(descs, lifetimes).has_value());
        CHECK((*pool)->GetAliasingSavingsBytes() == 0);
    }
    SUBCASE("aliasing disabled saves nothing")
    {
        (*pool)->SetAliasingEnabled(false);
        const std::array<Rg::TransientLifetime, 2> lifetimes = {Rg::TransientLifetime{.first = 0, .last = 1},
                                                                Rg::TransientLifetime{.first = 2, .last = 3}};
        REQUIRE((*pool)->Prepare(descs, lifetimes).has_value());
        CHECK((*pool)->GetAliasingSavingsBytes() == 0);
    }
    CHECK((*device)->GetDebugMessageCount() == 0);
}

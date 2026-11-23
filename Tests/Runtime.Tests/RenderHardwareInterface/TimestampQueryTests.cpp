#include <array>
#include <cstdint>

#include <doctest/doctest.h>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/TimestampQuery.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;

    // 2 つの値の差が 0 にならないよう、大きな描画先を何回もクリアする。
    constexpr uint32_t TARGET_SIZE = 2048;
    constexpr uint32_t CLEAR_COUNT = 16;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
}

TEST_CASE("timestamps around a clear differ and the frequency is positive")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto query = Rhi::TimestampQuery::Create(**device, 4, 2);
    REQUIRE(query.has_value());
    CHECK((*query)->GetFrequency() > 0);
    const auto target =
        Rhi::Texture::CreateRenderTarget(**device, TARGET_SIZE, TARGET_SIZE, Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
    REQUIRE(target.has_value());
    const auto commands = Rhi::CommandList::Create(**device);
    REQUIRE(commands.has_value());

    for (uint32_t slot = 0; slot < 2; ++slot)
    {
        REQUIRE((*commands)->Begin().has_value());
        (*query)->Write(**commands, slot, 0);
        for (uint32_t clear = 0; clear < CLEAR_COUNT; ++clear)
        {
            (*commands)->ClearRenderTarget(**target, CLEAR_COLOR);
        }
        (*query)->Write(**commands, slot, 1);
        (*query)->Resolve(**commands, slot, 2);
        REQUIRE((*commands)->End().has_value());
        REQUIRE((*device)->ExecuteAndWait(**commands).has_value());

        std::array<uint64_t, 2> ticks = {};
        REQUIRE((*query)->ReadTicks(slot, ticks).has_value());
        CHECK(ticks[1] > ticks[0]);
    }
    CHECK((*device)->GetDebugMessageCount() == 0);
}

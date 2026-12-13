#include <array>
#include <cstdint>
#include <cstdlib>
#include <ranges>
#include <vector>

#include <doctest/doctest.h>

#include "Common/Tolerances.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Texture.h"

// ウィンドウもスワップチェーンも使わずに描いて読み戻す。
TEST_CASE("clearing an offscreen render target reads back the clear color within 1/255")
{
    constexpr uint32_t WIDTH = 64;
    constexpr uint32_t HEIGHT = 64;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    constexpr std::array<int32_t, 4> EXPECTED = {64, 128, 191, 255}; // round(c × 255)
    const double tolerance = SDEngine::Tests::GetTolerance("clear_color.channel_error");

    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto target = SDEngine::RenderHardwareInterface::Texture::CreateRenderTarget(
        **device, WIDTH, HEIGHT, SDEngine::RenderHardwareInterface::Format::Rgba8Unorm, CLEAR_COLOR);
    REQUIRE(target.has_value());
    auto readback = SDEngine::RenderHardwareInterface::ReadbackBuffer::Create(**device, **target);
    REQUIRE(readback.has_value());
    auto commands = SDEngine::RenderHardwareInterface::CommandList::Create(**device);
    REQUIRE(commands.has_value());

    REQUIRE((*commands)->Begin().has_value());
    (*commands)->ClearRenderTarget(**target, CLEAR_COLOR);
    (*commands)->CopyTextureToReadback(**target, **readback);
    REQUIRE((*commands)->End().has_value());
    REQUIRE((*device)->ExecuteAndWait(**commands).has_value());

    const auto pixels = (*readback)->Read();
    REQUIRE(pixels.has_value());
    REQUIRE(pixels->size() == WIDTH * HEIGHT * 4);
    uint32_t mismatches = 0;
    for (const auto& [index, value] : std::views::enumerate(*pixels))
    {
        const int32_t expected = EXPECTED[static_cast<uint32_t>(index) % 4];
        if (std::abs(static_cast<int32_t>(value) - expected) > tolerance)
        {
            ++mismatches;
        }
    }
    CHECK(mismatches == 0);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// 遅れの測定は、読み戻したバッファから 1 画素だけを読む（全体のコピーと詰め直しをしない）。
TEST_CASE("ReadbackBuffer::ReadPixel reads one pixel and refuses a pixel outside the texture")
{
    constexpr uint32_t WIDTH = 40;
    constexpr uint32_t HEIGHT = 30;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};

    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto target = SDEngine::RenderHardwareInterface::Texture::CreateRenderTarget(
        **device, WIDTH, HEIGHT, SDEngine::RenderHardwareInterface::Format::Rgba8Unorm, CLEAR_COLOR);
    REQUIRE(target.has_value());
    auto readback = SDEngine::RenderHardwareInterface::ReadbackBuffer::Create(**device, **target);
    REQUIRE(readback.has_value());
    auto commands = SDEngine::RenderHardwareInterface::CommandList::Create(**device);
    REQUIRE(commands.has_value());
    REQUIRE((*commands)->Begin().has_value());
    (*commands)->ClearRenderTarget(**target, CLEAR_COLOR);
    (*commands)->CopyTextureToReadback(**target, **readback);
    REQUIRE((*commands)->End().has_value());
    REQUIRE((*device)->ExecuteAndWait(**commands).has_value());

    const auto pixels = (*readback)->Read();
    REQUIRE(pixels.has_value());
    for (const auto [x, y] : {std::pair<uint32_t, uint32_t>{0, 0}, {WIDTH - 1, HEIGHT - 1}, {7, 21}})
    {
        const auto pixel = (*readback)->ReadPixel(x, y);
        REQUIRE(pixel.has_value());
        const uint8_t* expected = pixels->data() + (static_cast<uint64_t>(y) * WIDTH + x) * 4;
        const uint32_t packed = static_cast<uint32_t>(expected[0]) | (static_cast<uint32_t>(expected[1]) << 8) |
                                (static_cast<uint32_t>(expected[2]) << 16) | (static_cast<uint32_t>(expected[3]) << 24);
        CHECK(*pixel == packed);
    }
    CHECK_FALSE((*readback)->ReadPixel(WIDTH, 0).has_value());
    CHECK_FALSE((*readback)->ReadPixel(0, HEIGHT).has_value());
    CHECK((*device)->GetDebugMessageCount() == 0);
}

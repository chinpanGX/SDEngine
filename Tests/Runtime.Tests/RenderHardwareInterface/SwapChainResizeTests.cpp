#include <cstdint>
#include <ranges>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Window.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderHardwareInterface/Texture.h"

// FR-SV-01 の受け入れ条件 1: リサイズを繰り返しても Debug Layer のエラーが 0（GPU を使う。D-TST-10）。
namespace
{
    struct Size
    {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // 偶数の 50 通り。丸めに頼らない値（作業の計画の「決めたこと」3）。
    std::vector<Size> FiftySizes()
    {
        std::vector<Size> sizes;
        for (uint32_t index = 0; index < 50; ++index)
        {
            sizes.push_back({.width = 2 * (60 + (index * 37) % 400), .height = 2 * (40 + (index * 53) % 300)});
        }
        return sizes;
    }
}

TEST_CASE("resizing a child window swap chain 50 times leaves no debug layer messages")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto parent = SDEngine::Window::Create("parent", 640, 360, false);
    REQUIRE(parent.has_value());
    auto child = SDEngine::Window::CreateChild((*parent)->GetHandleValue(), 320, 180);
    REQUIRE(child.has_value());
    auto swap_chain = SDEngine::RenderHardwareInterface::SwapChain::Create(**device, (*child)->GetHandle(), 320, 180);
    REQUIRE(swap_chain.has_value());

    for (const Size& size : FiftySizes())
    {
        REQUIRE((*swap_chain)->Resize(size.width, size.height).has_value());
        CHECK((*swap_chain)->GetWidth() == size.width);
        CHECK((*swap_chain)->GetHeight() == size.height);
        CHECK((*swap_chain)->GetCurrentBackBuffer().GetWidth() == size.width);
        CHECK((*swap_chain)->GetCurrentBackBuffer().GetHeight() == size.height);
    }
    REQUIRE((*device)->WaitForIdle().has_value());
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("a swap chain still presents after it was resized")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto window = SDEngine::Window::Create("window", 320, 180, false);
    REQUIRE(window.has_value());
    auto swap_chain = SDEngine::RenderHardwareInterface::SwapChain::Create(**device, (*window)->GetHandle(), 320, 180);
    REQUIRE(swap_chain.has_value());

    REQUIRE((*swap_chain)->Resize(400, 200).has_value());
    CHECK((*swap_chain)->Present().has_value());
    REQUIRE((*device)->WaitForIdle().has_value());
    CHECK((*device)->GetDebugMessageCount() == 0);
}

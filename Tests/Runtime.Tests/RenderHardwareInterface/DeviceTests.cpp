#include <doctest/doctest.h>

#include "RenderHardwareInterface/Device.h"

TEST_CASE("Device is created with the debug layer and reports no debug messages")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    CHECK((*device)->GetD3D12Device() != nullptr);
    CHECK((*device)->GetDirectQueue() != nullptr);
    REQUIRE((*device)->WaitForIdle().has_value());
    CHECK((*device)->GetDebugMessageCount() == 0);
}

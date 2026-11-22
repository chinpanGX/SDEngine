#include <ostream>
#include <string>

#include <doctest/doctest.h>

#include "RenderHardwareInterface/AgilitySdk.h"
#include "RenderHardwareInterface/Device.h"

// 受け入れ条件 2（FR-RHI-01）。exe の書き出し（AgilitySdkExports.cpp）が効かないと、OS の D3D12Core.dll が読まれる。
TEST_CASE("the Agility SDK 1.620 is loaded from the D3D12 folder next to the exe")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = false});
    REQUIRE(device.has_value());
    const auto sdk = SDEngine::RenderHardwareInterface::GetLoadedAgilitySdkVersion();
    REQUIRE(sdk.has_value());
    INFO("D3D12Core.dll: ", sdk->path, " ", sdk->major, ".", sdk->minor, ".", sdk->build, ".", sdk->revision);
    CHECK(sdk->minor == 620);
    CHECK(sdk->path.find("\\D3D12\\D3D12Core.dll") != std::string::npos);
}

#include <doctest/doctest.h>

#include <d3d12.h>
#include <wrl/client.h>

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

TEST_CASE("Device counts the errors and warnings of the debug layer")
{
    // ほかのテストの数に混ざらないように、このテストだけの Device で出す。
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> queue;
    REQUIRE(SUCCEEDED((*device)->GetD3D12Device()->QueryInterface(IID_PPV_ARGS(&queue))));

    // 数が 0 のままでも「メッセージが無い」と区別できないので、数え上げが働くことを本物の通り道で確かめる。
    REQUIRE(SUCCEEDED(queue->AddApplicationMessage(D3D12_MESSAGE_SEVERITY_WARNING, "counting test warning")));
    CHECK((*device)->GetDebugWarningCount() == 1);
    CHECK((*device)->GetDebugErrorCount() == 0);

    REQUIRE(SUCCEEDED(queue->AddApplicationMessage(D3D12_MESSAGE_SEVERITY_ERROR, "counting test error")));
    CHECK((*device)->GetDebugErrorCount() == 1);
    CHECK((*device)->GetDebugMessageCount() == 2);

    // 情報のメッセージは、エラーでも警告でもないので数えない。
    REQUIRE(SUCCEEDED(queue->AddApplicationMessage(D3D12_MESSAGE_SEVERITY_INFO, "counting test info")));
    CHECK((*device)->GetDebugMessageCount() == 2);
}

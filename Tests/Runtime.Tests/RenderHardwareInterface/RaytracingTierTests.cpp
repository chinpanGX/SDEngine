#include <cstdint>
#include <cstdio>
#include <string>

#include <d3d12.h>
#include <doctest/doctest.h>
#include <wrl/client.h>

#include "Common/RaytracingSupport.h"
#include "RenderHardwareInterface/Device.h"

namespace Rhi = SDEngine::RenderHardwareInterface;

// GetRaytracingTier は D3D12_OPTIONS5 の RaytracingTier をそのまま返す（NFR-01）。DXR が無い GPU でも回る。
TEST_CASE("Device reports the RaytracingTier of D3D12_OPTIONS5")
{
    auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
    REQUIRE(Rhi::QueryFeatureSupport(*(*device)->GetD3D12Device(), D3D12_FEATURE_D3D12_OPTIONS5, &options,
                                     sizeof(options)));
    CHECK(static_cast<uint32_t>((*device)->GetRaytracingTier()) == static_cast<uint32_t>(options.RaytracingTier));
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// RT のテストの形（NFR-01、D-GI-13）。名前に [rt] を付け、スイート RequiresRaytracing に入れる。
// DXR Tier 1.1 が無い環境では「RT-SKIP:」の行を出して終える。RunTests.bat はこの行があれば SKIP と書き、PASS
// に数えない。
TEST_SUITE("RequiresRaytracing")
{
    TEST_CASE("[rt] device supports DXR Tier 1.1 and ID3D12Device5")
    {
        auto device = Rhi::Device::Create({.enable_debug_layer = true});
        REQUIRE(device.has_value());
        if (const auto reason = SDEngine::Tests::GetRaytracingSkipReason(**device))
        {
            std::fputs(("RT-SKIP: " + *reason + "\n").c_str(), stdout);
            return;
        }
        CHECK((*device)->GetRaytracingTier() >= Rhi::RaytracingTier::Tier1_1);
        // DXR（レイクエリとアクセラレーション構造）は ID3D12Device5 から使う。
        Microsoft::WRL::ComPtr<ID3D12Device5> device5;
        CHECK(SUCCEEDED((*device)->GetD3D12Device()->QueryInterface(IID_PPV_ARGS(&device5))));
        CHECK((*device)->GetDebugMessageCount() == 0);
    }
}

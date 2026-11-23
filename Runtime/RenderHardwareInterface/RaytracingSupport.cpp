#include "pch.h"

#include "RenderHardwareInterface/RaytracingSupport.h"

#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    RaytracingTier QueryRaytracingTier(ID3D12Device& device) noexcept
    {
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
        if (FAILED(device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options))))
        {
            return RaytracingTier::NotSupported;
        }
        switch (options.RaytracingTier)
        {
        case D3D12_RAYTRACING_TIER_1_0:
            return RaytracingTier::Tier1_0;
        case D3D12_RAYTRACING_TIER_1_1:
            return RaytracingTier::Tier1_1;
        default:
            // Tier 1.1 より上が出たときも、1.1 の機能は使える。
            return options.RaytracingTier > D3D12_RAYTRACING_TIER_1_1 ? RaytracingTier::Tier1_1
                                                                      : RaytracingTier::NotSupported;
        }
    }

    RaytracingTier GetRaytracingTier(Device& device) noexcept
    {
        return device.GetRaytracingTier();
    }
}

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
        // 1.1 より上（1.2 など）は 1.1 の機能も使えるので、値を保ったまま 1.1 以上として扱える。
        const auto value = static_cast<uint32_t>(options.RaytracingTier);
        if (value >= static_cast<uint32_t>(RaytracingTier::Tier1_2))
        {
            return RaytracingTier::Tier1_2;
        }
        return value == static_cast<uint32_t>(RaytracingTier::Tier1_1)   ? RaytracingTier::Tier1_1
               : value == static_cast<uint32_t>(RaytracingTier::Tier1_0) ? RaytracingTier::Tier1_0
                                                                         : RaytracingTier::NotSupported;
    }

    const char* ToString(RaytracingTier tier) noexcept
    {
        switch (tier)
        {
        case RaytracingTier::Tier1_0:
            return "1.0";
        case RaytracingTier::Tier1_1:
            return "1.1";
        case RaytracingTier::Tier1_2:
            return "1.2";
        default:
            return "非対応";
        }
    }

    RaytracingTier GetRaytracingTier(Device& device) noexcept
    {
        return device.GetRaytracingTier();
    }
}

#pragma once

#include <cstdint>

struct ID3D12Device;

namespace SDEngine::RenderHardwareInterface
{
    class Device;

    // DXR の Tier（D3D12_RAYTRACING_TIER の値と同じ並び）。
    enum class RaytracingTier : uint32_t
    {
        NotSupported = 0,
        Tier1_0 = 10,
        Tier1_1 = 11,
    };

    // device の DXR の Tier を問い合わせる（D3D12_FEATURE_D3D12_OPTIONS5）。問い合わせに失敗したら NotSupported。
    [[nodiscard]] RaytracingTier QueryRaytracingTier(ID3D12Device& device) noexcept;
    [[nodiscard]] RaytracingTier GetRaytracingTier(Device& device) noexcept;

    // RayQuery（DXR 1.1）を使う機能（BLAS と TLAS、RT のパス）を使えるか。
    [[nodiscard]] inline bool SupportsRayQuery(Device& device) noexcept
    {
        return GetRaytracingTier(device) >= RaytracingTier::Tier1_1;
    }
}

#include "pch.h"

#include "RenderHardwareInterface/RaytracingSupport.h"

#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    bool QueryFeatureSupport(ID3D12Device& device, uint32_t feature, void* data, uint32_t size_bytes) noexcept
    {
        const auto d3d_feature = static_cast<D3D12_FEATURE>(feature);
        Microsoft::WRL::ComPtr<ID3D12Device16> device16;
        if (SUCCEEDED(device.QueryInterface(IID_PPV_ARGS(&device16))))
        {
            // ビルドに使った SDK の版を渡すと、後の版で足された機能が報告に混ざらない。
            return SUCCEEDED(device16->CheckFeatureSupport1(d3d_feature, data, size_bytes, D3D12_SDK_VERSION));
        }
        // 古いランタイムには新しい問い合わせが無い。
        return SUCCEEDED(device.CheckFeatureSupport(d3d_feature, data, size_bytes));
    }

    RaytracingTier QueryRaytracingTier(ID3D12Device& device) noexcept
    {
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
        if (!QueryFeatureSupport(device, D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options)))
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

    ShaderExecutionReorderingSupport DecideSerSupport(const ShaderExecutionReorderingReport& report) noexcept
    {
        if (report.highest_shader_model < 0x69 || report.raytracing_tier < RaytracingTier::Tier1_2)
        {
            return ShaderExecutionReorderingSupport::None;
        }
        return report.reorder_in_compute ? ShaderExecutionReorderingSupport::Compute
                                         : ShaderExecutionReorderingSupport::RayGenerationOnly;
    }

    ShaderExecutionReorderingReport QueryShaderExecutionReordering(ID3D12Device& device) noexcept
    {
        ShaderExecutionReorderingReport report;
        D3D12_FEATURE_DATA_SHADER_MODEL shader_model = {D3D_SHADER_MODEL_6_9};
        if (QueryFeatureSupport(device, D3D12_FEATURE_SHADER_MODEL, &shader_model, sizeof(shader_model)))
        {
            report.highest_shader_model = static_cast<uint32_t>(shader_model.HighestShaderModel);
        }
        report.raytracing_tier = QueryRaytracingTier(device);
        D3D12_FEATURE_DATA_D3D12_OPTIONS22 options = {};
        if (QueryFeatureSupport(device, D3D12_FEATURE_D3D12_OPTIONS22, &options, sizeof(options)))
        {
            report.actually_reorders = options.ShaderExecutionReorderingActuallyReorders != FALSE;
        }
        return report;
    }

    const char* ToString(ShaderExecutionReorderingSupport support) noexcept
    {
        switch (support)
        {
        case ShaderExecutionReorderingSupport::RayGenerationOnly:
            return "RayGenerationOnly";
        case ShaderExecutionReorderingSupport::Compute:
            return "Compute";
        default:
            return "None";
        }
    }

    ShaderExecutionReorderingSupport SupportsShaderExecutionReordering(Device& device) noexcept
    {
        return device.GetShaderExecutionReorderingSupport();
    }
}

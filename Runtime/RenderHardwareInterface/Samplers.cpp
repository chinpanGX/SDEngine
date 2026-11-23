#include "pch.h"

#include "RenderHardwareInterface/Samplers.h"

#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        D3D12_SAMPLER_DESC MakeSamplerDesc(D3D12_FILTER filter,
                                           D3D12_TEXTURE_ADDRESS_MODE address = D3D12_TEXTURE_ADDRESS_MODE_CLAMP)
        {
            D3D12_SAMPLER_DESC desc = {};
            desc.Filter = filter;
            desc.AddressU = address;
            desc.AddressV = address;
            desc.AddressW = address;
            desc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            desc.MaxLOD = D3D12_FLOAT32_MAX;
            return desc;
        }
    }

    void CreateDefaultSamplers(Device& device, DescriptorHeap& heap)
    {
        const D3D12_SAMPLER_DESC point = MakeSamplerDesc(D3D12_FILTER_MIN_MAG_MIP_POINT);
        const D3D12_SAMPLER_DESC linear = MakeSamplerDesc(D3D12_FILTER_MIN_MAG_MIP_LINEAR);
        device.GetD3D12Device()->CreateSampler(&point, heap.GetSamplerCpuHandle(POINT_SAMPLER_INDEX));
        const D3D12_SAMPLER_DESC linear_wrap =
            MakeSamplerDesc(D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_WRAP);
        device.GetD3D12Device()->CreateSampler(&linear, heap.GetSamplerCpuHandle(LINEAR_SAMPLER_INDEX));
        device.GetD3D12Device()->CreateSampler(&linear_wrap, heap.GetSamplerCpuHandle(LINEAR_WRAP_SAMPLER_INDEX));
        // 影の比較（Reverse-Z: 近いほど深度が大きいので、参照が保存以上なら光が当たる）。
        D3D12_SAMPLER_DESC shadow = MakeSamplerDesc(D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT);
        shadow.ComparisonFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
        device.GetD3D12Device()->CreateSampler(&shadow, heap.GetSamplerCpuHandle(SHADOW_COMPARISON_SAMPLER_INDEX));
    }
}

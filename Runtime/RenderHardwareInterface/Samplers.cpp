#include "pch.h"

#include "RenderHardwareInterface/Samplers.h"

#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        D3D12_SAMPLER_DESC MakeSamplerDesc(D3D12_FILTER filter)
        {
            D3D12_SAMPLER_DESC desc = {};
            desc.Filter = filter;
            desc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            desc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            desc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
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
        device.GetD3D12Device()->CreateSampler(&linear, heap.GetSamplerCpuHandle(LINEAR_SAMPLER_INDEX));
    }
}

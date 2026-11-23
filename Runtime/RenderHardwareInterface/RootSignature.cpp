#include "pch.h"

#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    RootSignature::~RootSignature() = default;

    Result<std::unique_ptr<RootSignature>> RootSignature::Create(Device& device)
    {
        D3D12_ROOT_PARAMETER1 constants = {};
        constants.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        constants.Constants.Num32BitValues = CONSTANT_COUNT;
        // bindless のテクスチャとサンプラの番号を、ピクセルシェーダでも読む（FR-RHI-04）。
        constants.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc = {};
        desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        desc.Desc_1_1.NumParameters = 1;
        desc.Desc_1_1.pParameters = &constants;
        desc.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED |
                              D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED;
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        HRESULT hr = D3D12SerializeVersionedRootSignature(&desc, &blob, nullptr);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        std::unique_ptr<RootSignature> root(new RootSignature());
        hr = device.GetD3D12Device()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                          IID_PPV_ARGS(&root->handle));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return root;
    }
}

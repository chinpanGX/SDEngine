#include "pch.h"

#include "RenderHardwareInterface/PipelineState.h"

#include <d3dx12.h>
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Internal.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace SDEngine::RenderHardwareInterface
{
    GraphicsPipelineState::~GraphicsPipelineState() = default;

    Result<std::unique_ptr<GraphicsPipelineState>> GraphicsPipelineState::Create(
        Device& device, const RootSignature& root, const ShaderBinary& vertex, const ShaderBinary& pixel, Format format)
    {
        return Create(device, root, vertex, pixel, format, GraphicsPipelineOptions{});
    }

    Result<std::unique_ptr<GraphicsPipelineState>> GraphicsPipelineState::Create(
        Device& device, const RootSignature& root, const ShaderBinary& vertex, const ShaderBinary& pixel, Format format,
        const GraphicsPipelineOptions& options)
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
        desc.pRootSignature = root.Get();
        desc.VS = {vertex.bytes.data(), vertex.bytes.size()};
        desc.PS = {pixel.bytes.data(), pixel.bytes.size()};
        desc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        desc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        if (options.double_sided)
        {
            desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        }
        desc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
        desc.DepthStencilState.DepthEnable = options.depth_format.has_value() ? TRUE : FALSE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        // Reverse-Z: 近いほど深度が大きい（D-CNV-02）。
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER;
        if (options.depth_format)
        {
            desc.DSVFormat = Detail::ToDxgiFormat(*options.depth_format);
        }
        desc.SampleMask = UINT_MAX;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = Detail::ToDxgiFormat(format);
        desc.SampleDesc.Count = 1;
        std::unique_ptr<GraphicsPipelineState> pipeline(new GraphicsPipelineState());
        const HRESULT hr = device.GetD3D12Device()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline->handle));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return pipeline;
    }
}

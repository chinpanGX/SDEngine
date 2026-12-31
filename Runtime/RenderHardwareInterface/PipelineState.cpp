#include "pch.h"

#include "RenderHardwareInterface/PipelineState.h"

#include "Core/Assert.h"
#include <ranges>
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
        return Create(device, root, vertex, pixel, std::span<const Format>(&format, 1), options);
    }

    Result<std::unique_ptr<GraphicsPipelineState>> GraphicsPipelineState::Create(
        Device& device, const RootSignature& root, const ShaderBinary& vertex, const ShaderBinary& pixel,
        std::span<const Format> color_formats, const GraphicsPipelineOptions& options)
    {
        Check(color_formats.size() <= D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT, "描画先の数が上限（8）を超えた");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
        desc.pRootSignature = root.Get();
        desc.VS = {vertex.bytes.data(), vertex.bytes.size()};
        desc.PS = {pixel.bytes.data(), pixel.bytes.size()};
        Check(static_cast<int>(options.alpha_blend) + static_cast<int>(options.premultiplied_alpha) +
                      static_cast<int>(options.additive_blend) + static_cast<int>(options.multiply_blend) +
                      static_cast<int>(options.destination_alpha_additive) <=
                  1,
              "ブレンドの指定は 1 つだけにする");
        desc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        if (options.alpha_blend && !color_formats.empty())
        {
            D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
            blend.BlendEnable = TRUE;
            blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
            blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            blend.BlendOp = D3D12_BLEND_OP_ADD;
            // 描く先のアルファは変えない。
            blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
            blend.DestBlendAlpha = D3D12_BLEND_ONE;
            blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        if (options.premultiplied_alpha && !color_formats.empty())
        {
            D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
            blend.BlendEnable = TRUE;
            blend.SrcBlend = D3D12_BLEND_ONE;
            blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            blend.BlendOp = D3D12_BLEND_OP_ADD;
            blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
            blend.DestBlendAlpha = D3D12_BLEND_ONE;
            blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        if (options.additive_blend && !color_formats.empty())
        {
            D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
            blend.BlendEnable = TRUE;
            blend.SrcBlend = D3D12_BLEND_ONE;
            blend.DestBlend = D3D12_BLEND_ONE;
            blend.BlendOp = D3D12_BLEND_OP_ADD;
            blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
            blend.DestBlendAlpha = D3D12_BLEND_ONE;
            blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        if (options.multiply_blend && !color_formats.empty())
        {
            D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
            blend.BlendEnable = TRUE;
            blend.SrcBlend = D3D12_BLEND_ZERO;
            blend.DestBlend = D3D12_BLEND_SRC_COLOR;
            blend.BlendOp = D3D12_BLEND_OP_ADD;
            blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
            blend.DestBlendAlpha = D3D12_BLEND_ONE;
            blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        if (options.destination_alpha_additive && !color_formats.empty())
        {
            D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
            blend.BlendEnable = TRUE;
            blend.SrcBlend = D3D12_BLEND_DEST_ALPHA;
            blend.DestBlend = D3D12_BLEND_ONE;
            blend.BlendOp = D3D12_BLEND_OP_ADD;
            blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
            blend.DestBlendAlpha = D3D12_BLEND_ONE;
            blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        if (options.attenuate_destination_alpha && !color_formats.empty() &&
            (options.alpha_blend || options.premultiplied_alpha || options.multiply_blend))
        {
            desc.BlendState.RenderTarget[0].DestBlendAlpha =
                options.multiply_blend ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_INV_SRC_ALPHA;
        }
        desc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        if (options.fill_mode == FillMode::Wireframe)
        {
            desc.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME;
        }
        if (options.double_sided)
        {
            desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        }
        else if (options.cull_front)
        {
            desc.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
        }
        desc.RasterizerState.DepthBias = options.depth_bias;
        desc.RasterizerState.SlopeScaledDepthBias = options.slope_scaled_depth_bias;
        desc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
        desc.DepthStencilState.DepthEnable = options.depth_format.has_value() ? TRUE : FALSE;
        desc.DepthStencilState.DepthWriteMask =
            options.depth_write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        // Reverse-Z: 近いほど深度が大きい。
        switch (options.depth_compare)
        {
        case DepthCompare::Greater:
            desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER;
            break;
        case DepthCompare::Equal:
            desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_EQUAL;
            break;
        case DepthCompare::LessEqual:
            desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
            break;
        }
        if (options.stencil != StencilMode::None)
        {
            Check(options.depth_format.has_value(), "ステンシルは深度の形式があるときだけ使える");
            desc.DepthStencilState.StencilEnable = TRUE;
            desc.DepthStencilState.StencilReadMask = 0xFF;
            const bool writes = options.stencil == StencilMode::WriteReference;
            desc.DepthStencilState.StencilWriteMask = writes ? 0xFF : 0;
            D3D12_DEPTH_STENCILOP_DESC face = {};
            face.StencilFailOp = D3D12_STENCIL_OP_KEEP;
            face.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
            face.StencilPassOp = writes ? D3D12_STENCIL_OP_REPLACE : D3D12_STENCIL_OP_KEEP;
            face.StencilFunc = writes ? D3D12_COMPARISON_FUNC_ALWAYS : D3D12_COMPARISON_FUNC_EQUAL;
            desc.DepthStencilState.FrontFace = face;
            desc.DepthStencilState.BackFace = face;
        }
        else
        {
            desc.DepthStencilState.StencilEnable = FALSE;
        }
        if (options.depth_format)
        {
            desc.DSVFormat = Detail::ToDxgiFormat(*options.depth_format);
        }
        desc.SampleMask = UINT_MAX;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = static_cast<UINT>(color_formats.size());
        for (const auto& [index, format] : std::views::enumerate(color_formats))
        {
            desc.RTVFormats[index] = Detail::ToDxgiFormat(format);
        }
        desc.SampleDesc.Count = 1;
        std::unique_ptr<GraphicsPipelineState> pipeline(new GraphicsPipelineState());
        const HRESULT hr = device.GetD3D12Device()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline->handle));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return pipeline;
    }

    ComputePipelineState::~ComputePipelineState() = default;

    Result<std::unique_ptr<ComputePipelineState>> ComputePipelineState::Create(Device& device,
                                                                               const RootSignature& root,
                                                                               const ShaderBinary& compute)
    {
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
        desc.pRootSignature = root.Get();
        desc.CS = {compute.bytes.data(), compute.bytes.size()};
        std::unique_ptr<ComputePipelineState> pipeline(new ComputePipelineState());
        const HRESULT hr = device.GetD3D12Device()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline->handle));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return pipeline;
    }
}

#include "pch.h"

#include "RenderHardwareInterface/Texture.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Internal.h"
#include "RenderHardwareInterface/MemoryAllocator.h"

namespace SDEngine::RenderHardwareInterface
{
    Texture::~Texture() = default;

    Result<std::unique_ptr<Texture>> Texture::CreateRenderTarget(Device& device, uint32_t width, uint32_t height,
                                                                 Format format, std::span<const float, 4> clear_color)
    {
        Check(width > 0 && height > 0, "テクスチャの大きさが 0");

        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = Detail::ToDxgiFormat(format);
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

        D3D12_CLEAR_VALUE clear_value = {};
        clear_value.Format = desc.Format;
        std::ranges::copy(clear_color, clear_value.Color);
        constexpr D3D12_RESOURCE_STATES INITIAL_STATE = D3D12_RESOURCE_STATE_RENDER_TARGET;
        auto created = device.GetMemoryAllocator().CreateResource(
            desc, D3D12_HEAP_TYPE_DEFAULT, static_cast<uint32_t>(INITIAL_STATE), &clear_value);
        if (!created)
        {
            return std::unexpected(created.error());
        }
        Microsoft::WRL::ComPtr<ID3D12Resource> resource(created->GetResource());
        auto texture = WrapRenderTarget(device, std::move(resource), format, static_cast<uint32_t>(INITIAL_STATE));
        if (!texture)
        {
            return texture;
        }
        // 確保は、リソースを使い終えるまで持つ。
        (*texture)->allocation = std::move(*created);
        return texture;
    }

    Result<std::unique_ptr<Texture>> Texture::WrapRenderTarget(Device& device,
                                                               Microsoft::WRL::ComPtr<ID3D12Resource> resource,
                                                               Format format, uint32_t state)
    {
        Check(resource != nullptr, "包むリソースが null");
        const D3D12_RESOURCE_DESC desc = resource->GetDesc();

        std::unique_ptr<Texture> texture(new Texture());
        texture->resource = std::move(resource);
        texture->width = static_cast<uint32_t>(desc.Width);
        texture->height = desc.Height;
        texture->format = format;
        texture->state = state;
        if (const auto created = texture->CreateRtv(device); !created)
        {
            return std::unexpected(created.error());
        }
        return texture;
    }

    Result<void> Texture::CreateRtv(Device& device)
    {
        const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = 1};
        const HRESULT hr = device.GetD3D12Device()->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&this->rtv_heap));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        D3D12_RENDER_TARGET_VIEW_DESC rtv_desc = {};
        rtv_desc.Format = Detail::ToDxgiFormat(this->format);
        rtv_desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        device.GetD3D12Device()->CreateRenderTargetView(this->resource.Get(), &rtv_desc,
                                                        this->rtv_heap->GetCPUDescriptorHandleForHeapStart());
        return {};
    }

    uint32_t Texture::GetWidth() const noexcept
    {
        return this->width;
    }

    uint32_t Texture::GetHeight() const noexcept
    {
        return this->height;
    }

    Format Texture::GetFormat() const noexcept
    {
        return this->format;
    }

    ID3D12Resource* Texture::GetResource() const noexcept
    {
        return this->resource.Get();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE Texture::GetRtv() const noexcept
    {
        return this->rtv_heap->GetCPUDescriptorHandleForHeapStart();
    }

    uint32_t Texture::GetState() const noexcept
    {
        return this->state;
    }

    void Texture::SetState(uint32_t new_state) noexcept
    {
        this->state = new_state;
    }
}

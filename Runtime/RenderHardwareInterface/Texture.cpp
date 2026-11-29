#include "pch.h"

#include "RenderHardwareInterface/Texture.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Internal.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/ResourceState.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        D3D12_RESOURCE_DESC MakeRenderTargetDesc(uint32_t width, uint32_t height, Format format)
        {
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
            return desc;
        }

        D3D12_CLEAR_VALUE MakeClearValue(DXGI_FORMAT format, std::span<const float, 4> clear_color)
        {
            D3D12_CLEAR_VALUE clear_value = {};
            clear_value.Format = format;
            std::ranges::copy(clear_color, clear_value.Color);
            return clear_value;
        }
    }

    Texture::~Texture() = default;

    ResourceAllocationInfo Texture::GetRenderTargetAllocationInfo(Device& device, uint32_t width, uint32_t height,
                                                                  Format format)
    {
        Check(width > 0 && height > 0, "テクスチャの大きさが 0");
        return device.GetMemoryAllocator().GetTextureAllocationInfo(MakeRenderTargetDesc(width, height, format));
    }

    Result<std::unique_ptr<Texture>> Texture::CreatePlacedRenderTarget(Device& device, const MemoryAllocation& heap,
                                                                       uint64_t offset, uint32_t width, uint32_t height,
                                                                       Format format,
                                                                       std::span<const float, 4> clear_color)
    {
        Check(width > 0 && height > 0, "テクスチャの大きさが 0");
        const D3D12_RESOURCE_DESC desc = MakeRenderTargetDesc(width, height, format);
        const D3D12_CLEAR_VALUE clear_value = MakeClearValue(desc.Format, clear_color);
        constexpr D3D12_RESOURCE_STATES INITIAL_STATE = D3D12_RESOURCE_STATE_RENDER_TARGET;
        auto placed = device.GetMemoryAllocator().CreatePlacedTexture(
            heap, offset, desc, static_cast<uint32_t>(INITIAL_STATE), &clear_value);
        if (!placed)
        {
            return std::unexpected(placed.error());
        }
        return WrapRenderTarget(device, std::move(*placed), format, static_cast<uint32_t>(INITIAL_STATE));
    }

    Result<std::unique_ptr<Texture>> Texture::CreateRenderTarget(Device& device, uint32_t width, uint32_t height,
                                                                 Format format, std::span<const float, 4> clear_color)
    {
        Check(width > 0 && height > 0, "テクスチャの大きさが 0");

        const D3D12_RESOURCE_DESC desc = MakeRenderTargetDesc(width, height, format);
        const D3D12_CLEAR_VALUE clear_value = MakeClearValue(desc.Format, clear_color);
        constexpr D3D12_RESOURCE_STATES INITIAL_STATE = D3D12_RESOURCE_STATE_RENDER_TARGET;
        auto created = device.GetMemoryAllocator().CreateResource(desc, D3D12_HEAP_TYPE_DEFAULT,
                                                                  static_cast<uint32_t>(INITIAL_STATE), &clear_value);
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

    Result<std::unique_ptr<Texture>> Texture::CreateDepthStencil(Device& device, uint32_t width, uint32_t height)
    {
        Check(width > 0 && height > 0, "テクスチャの大きさが 0");

        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        // Deferred Lighting が深度とステンシルを SRV で読むので、リソースは typeless で作り、DSV と SRV で
        // 形式を指定する。
        desc.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

        // Reverse-Z: 遠いほうが 0。
        D3D12_CLEAR_VALUE clear_value = {};
        clear_value.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        clear_value.DepthStencil.Depth = 0.0f;
        clear_value.DepthStencil.Stencil = 0;
        constexpr D3D12_RESOURCE_STATES INITIAL_STATE = D3D12_RESOURCE_STATE_DEPTH_WRITE;
        auto created = device.GetMemoryAllocator().CreateResource(desc, D3D12_HEAP_TYPE_DEFAULT,
                                                                  static_cast<uint32_t>(INITIAL_STATE), &clear_value);
        if (!created)
        {
            return std::unexpected(created.error());
        }
        std::unique_ptr<Texture> texture(new Texture());
        texture->resource = created->GetResource();
        texture->allocation = std::move(*created);
        texture->width = width;
        texture->height = height;
        texture->format = Format::D32FloatS8X24Uint;
        texture->state = static_cast<uint32_t>(INITIAL_STATE);
        texture->layout = texture->state == 0 ? ToEnhancedBarrierFromD3D12State(0).layout : LAYOUT_LEGACY;

        const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV, .NumDescriptors = 1};
        const HRESULT hr = device.GetD3D12Device()->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&texture->dsv_heap));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        D3D12_DEPTH_STENCIL_VIEW_DESC dsv_desc = {};
        dsv_desc.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        dsv_desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        device.GetD3D12Device()->CreateDepthStencilView(texture->resource.Get(), &dsv_desc,
                                                        texture->dsv_heap->GetCPUDescriptorHandleForHeapStart());
        return texture;
    }

    Result<std::unique_ptr<Texture>> Texture::CreateShadowMap(Device& device, uint32_t width, uint32_t height,
                                                              uint32_t array_size)
    {
        Check(width > 0 && height > 0 && array_size > 0, "影のテクスチャの大きさが 0");

        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = static_cast<UINT16>(array_size);
        desc.MipLevels = 1;
        // DSV は D32_FLOAT、SRV は R32_FLOAT で作るので、リソースは typeless。
        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

        D3D12_CLEAR_VALUE clear_value = {};
        clear_value.Format = DXGI_FORMAT_D32_FLOAT;
        clear_value.DepthStencil.Depth = 0.0f;
        constexpr D3D12_RESOURCE_STATES INITIAL_STATE = D3D12_RESOURCE_STATE_DEPTH_WRITE;
        auto created = device.GetMemoryAllocator().CreateResource(desc, D3D12_HEAP_TYPE_DEFAULT,
                                                                  static_cast<uint32_t>(INITIAL_STATE), &clear_value);
        if (!created)
        {
            return std::unexpected(created.error());
        }
        std::unique_ptr<Texture> texture(new Texture());
        texture->resource = created->GetResource();
        texture->allocation = std::move(*created);
        texture->width = width;
        texture->height = height;
        texture->array_size = array_size;
        texture->is_shadow_map = true;
        texture->format = Format::D32Float;
        texture->state = static_cast<uint32_t>(INITIAL_STATE);
        texture->layout = texture->state == 0 ? ToEnhancedBarrierFromD3D12State(0).layout : LAYOUT_LEGACY;

        const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
                                                      .NumDescriptors = array_size};
        const HRESULT hr = device.GetD3D12Device()->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&texture->dsv_heap));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        texture->dsv_increment =
            device.GetD3D12Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        for (uint32_t slice = 0; slice < array_size; ++slice)
        {
            D3D12_DEPTH_STENCIL_VIEW_DESC dsv_desc = {};
            dsv_desc.Format = DXGI_FORMAT_D32_FLOAT;
            dsv_desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
            dsv_desc.Texture2DArray.FirstArraySlice = slice;
            dsv_desc.Texture2DArray.ArraySize = 1;
            device.GetD3D12Device()->CreateDepthStencilView(texture->resource.Get(), &dsv_desc, texture->GetDsv(slice));
        }
        return texture;
    }

    Result<std::unique_ptr<Texture>> Texture::Create(Device& device, const TextureDesc& desc)
    {
        Check(desc.width > 0 && desc.height > 0, "テクスチャの大きさが 0");
        Check(desc.mip_levels > 0, "テクスチャのミップの段の数が 0");

        D3D12_RESOURCE_DESC resource_desc = {};
        resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        resource_desc.Width = desc.width;
        resource_desc.Height = desc.height;
        resource_desc.DepthOrArraySize = 1;
        resource_desc.MipLevels = static_cast<UINT16>(desc.mip_levels);
        resource_desc.Format = Detail::ToDxgiFormat(desc.format);
        resource_desc.SampleDesc.Count = 1;
        resource_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

        constexpr D3D12_RESOURCE_STATES INITIAL_STATE = D3D12_RESOURCE_STATE_COPY_DEST;
        auto created = device.GetMemoryAllocator().CreateResource(resource_desc, D3D12_HEAP_TYPE_DEFAULT,
                                                                  static_cast<uint32_t>(INITIAL_STATE), nullptr);
        if (!created)
        {
            return std::unexpected(created.error());
        }
        std::unique_ptr<Texture> texture(new Texture());
        texture->resource = created->GetResource();
        texture->allocation = std::move(*created);
        texture->width = desc.width;
        texture->height = desc.height;
        texture->mip_levels = desc.mip_levels;
        texture->format = desc.format;
        texture->state = static_cast<uint32_t>(INITIAL_STATE);
        texture->layout = texture->state == 0 ? ToEnhancedBarrierFromD3D12State(0).layout : LAYOUT_LEGACY;
        return texture;
    }

    Result<std::unique_ptr<Texture>> Texture::Create3D(Device& device, uint32_t width, uint32_t height, uint32_t depth,
                                                       Format format, bool allow_unordered_access)
    {
        Check(width > 0 && height > 0 && depth > 0, "3D テクスチャの大きさが 0");

        D3D12_RESOURCE_DESC resource_desc = {};
        // 奥行き 1 は 2D（CreateSrv、CreateUav も奥行きで 2D と 3D を分ける）。
        resource_desc.Dimension = depth > 1 ? D3D12_RESOURCE_DIMENSION_TEXTURE3D : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        resource_desc.Width = width;
        resource_desc.Height = height;
        resource_desc.DepthOrArraySize = static_cast<UINT16>(depth);
        resource_desc.MipLevels = 1;
        resource_desc.Format = Detail::ToDxgiFormat(format);
        resource_desc.SampleDesc.Count = 1;
        resource_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        if (allow_unordered_access)
        {
            resource_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        }

        constexpr D3D12_RESOURCE_STATES INITIAL_STATE = D3D12_RESOURCE_STATE_COPY_DEST;
        auto created = device.GetMemoryAllocator().CreateResource(resource_desc, D3D12_HEAP_TYPE_DEFAULT,
                                                                  static_cast<uint32_t>(INITIAL_STATE), nullptr);
        if (!created)
        {
            return std::unexpected(created.error());
        }
        std::unique_ptr<Texture> texture(new Texture());
        texture->resource = created->GetResource();
        texture->allocation = std::move(*created);
        texture->width = width;
        texture->height = height;
        texture->depth = depth;
        texture->format = format;
        texture->allow_unordered_access = allow_unordered_access;
        texture->state = static_cast<uint32_t>(INITIAL_STATE);
        texture->layout = texture->state == 0 ? ToEnhancedBarrierFromD3D12State(0).layout : LAYOUT_LEGACY;
        return texture;
    }

    Result<std::unique_ptr<Texture>> Texture::CreateStorage2D(Device& device, uint32_t width, uint32_t height,
                                                              Format format)
    {
        return Create3D(device, width, height, 1, format, true);
    }

    uint32_t Texture::GetDepth() const noexcept
    {
        return this->depth;
    }

    Result<void> Texture::CreateUav(DescriptorHeap& heap)
    {
        Check(this->allow_unordered_access, "allow_unordered_access でないテクスチャに UAV を作った");
        Check(!this->has_uav, "UAV を 2 回作った");
        const auto index = heap.AllocateResourceIndex();
        if (!index)
        {
            return std::unexpected(index.error());
        }
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
        uav.Format = Detail::ToDxgiFormat(this->format);
        if (this->depth > 1)
        {
            uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
            uav.Texture3D.WSize = this->depth;
        }
        else
        {
            uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        }
        Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
        Check(SUCCEEDED(this->resource->GetDevice(IID_PPV_ARGS(&d3d12_device))), "GetDevice に失敗した");
        d3d12_device->CreateUnorderedAccessView(this->resource.Get(), nullptr, &uav, heap.GetResourceCpuHandle(*index));
        this->uav_index = *index;
        this->has_uav = true;
        return {};
    }

    DescriptorIndex Texture::GetUavIndex() const noexcept
    {
        Check(this->has_uav, "UAV を作る前に番号を求めた");
        return this->uav_index;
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
        texture->layout = state == 0 ? ToEnhancedBarrierFromD3D12State(0).layout : LAYOUT_LEGACY;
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

    uint32_t Texture::GetMipLevels() const noexcept
    {
        return this->mip_levels;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE Texture::GetRtv() const noexcept
    {
        Check(this->rtv_heap != nullptr, "描画先として作っていないテクスチャの RTV を求めた");
        return this->rtv_heap->GetCPUDescriptorHandleForHeapStart();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE Texture::GetDsv() const noexcept
    {
        Check(this->dsv_heap != nullptr, "深度として作っていないテクスチャの DSV を求めた");
        return this->dsv_heap->GetCPUDescriptorHandleForHeapStart();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE Texture::GetDsv(uint32_t slice) const noexcept
    {
        Check(this->dsv_heap != nullptr && slice < this->array_size, "DSV のスライスの番号が範囲の外");
        D3D12_CPU_DESCRIPTOR_HANDLE handle = this->dsv_heap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(slice) * this->dsv_increment;
        return handle;
    }

    uint32_t Texture::GetArraySize() const noexcept
    {
        return this->array_size;
    }

    uint32_t Texture::GetState() const noexcept
    {
        return this->state;
    }

    void Texture::SetState(uint32_t new_state) noexcept
    {
        this->state = new_state;
    }

    uint32_t Texture::GetLayout() const noexcept
    {
        return this->layout;
    }

    void Texture::SetLayout(uint32_t new_layout) noexcept
    {
        this->layout = new_layout;
    }

    Result<void> Texture::CreateSrv(DescriptorHeap& heap)
    {
        Check(!this->has_srv, "SRV を 2 回作った");
        const auto index = heap.AllocateResourceIndex();
        if (!index)
        {
            return std::unexpected(index.error());
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
        srv.Format = Detail::ToDxgiFormat(this->format);
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = this->mip_levels;
        if (this->depth > 1)
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
            srv.Texture3D.MipLevels = 1;
        }
        if (this->is_shadow_map)
        {
            srv.Format = DXGI_FORMAT_R32_FLOAT;
            if (this->array_size > 1)
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                srv.Texture2DArray.MipLevels = 1;
                srv.Texture2DArray.ArraySize = this->array_size;
            }
        }

        Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
        Check(SUCCEEDED(this->resource->GetDevice(IID_PPV_ARGS(&d3d12_device))), "GetDevice に失敗した");
        d3d12_device->CreateShaderResourceView(this->resource.Get(), &srv, heap.GetResourceCpuHandle(*index));
        this->srv_index = *index;
        this->has_srv = true;
        return {};
    }

    DescriptorIndex Texture::GetSrvIndex() const noexcept
    {
        Check(this->has_srv, "SRV を作る前に番号を求めた");
        return this->srv_index;
    }

    Result<void> Texture::CreateDepthSrv(DescriptorHeap& heap)
    {
        Check(!this->has_srv, "SRV を 2 回作った");
        Check(this->dsv_heap != nullptr, "深度として作っていないテクスチャの深度の SRV を作った");
        const auto depth_index = heap.AllocateResourceIndex();
        if (!depth_index)
        {
            return std::unexpected(depth_index.error());
        }
        const auto stencil_index = heap.AllocateResourceIndex();
        if (!stencil_index)
        {
            // 取った番号は、まだ GPU が使っていないので、すぐ返してよい。
            heap.FreeResourceIndex(*depth_index, 0);
            return std::unexpected(stencil_index.error());
        }
        Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
        Check(SUCCEEDED(this->resource->GetDevice(IID_PPV_ARGS(&d3d12_device))), "GetDevice に失敗した");
        D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        srv.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        srv.Texture2D.PlaneSlice = 0;
        d3d12_device->CreateShaderResourceView(this->resource.Get(), &srv, heap.GetResourceCpuHandle(*depth_index));
        srv.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
        srv.Texture2D.PlaneSlice = 1;
        d3d12_device->CreateShaderResourceView(this->resource.Get(), &srv, heap.GetResourceCpuHandle(*stencil_index));
        this->srv_index = *depth_index;
        this->stencil_srv_index = *stencil_index;
        this->has_srv = true;
        return {};
    }

    bool Texture::HasSrv() const noexcept
    {
        return this->has_srv;
    }

    DescriptorIndex Texture::GetStencilSrvIndex() const noexcept
    {
        Check(this->has_srv && this->dsv_heap != nullptr, "深度の SRV を作る前にステンシルの番号を求めた");
        return this->stencil_srv_index;
    }

    CopyableFootprints Texture::GetCopyableFootprints() const
    {
        const D3D12_RESOURCE_DESC desc = this->resource->GetDesc();
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(this->mip_levels);
        std::vector<UINT> row_counts(this->mip_levels);
        std::vector<UINT64> row_sizes(this->mip_levels);
        CopyableFootprints result;
        Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
        Check(SUCCEEDED(this->resource->GetDevice(IID_PPV_ARGS(&d3d12_device))), "GetDevice に失敗した");
        d3d12_device->GetCopyableFootprints(&desc, 0, this->mip_levels, 0, layouts.data(), row_counts.data(),
                                            row_sizes.data(), &result.total_bytes);
        result.subresources.reserve(this->mip_levels);
        for (uint32_t mip = 0; mip < this->mip_levels; ++mip)
        {
            result.subresources.push_back({.offset = layouts[mip].Offset,
                                           .width = layouts[mip].Footprint.Width,
                                           .height = layouts[mip].Footprint.Height,
                                           .row_pitch = layouts[mip].Footprint.RowPitch,
                                           .row_count = row_counts[mip],
                                           .row_bytes = row_sizes[mip]});
        }
        return result;
    }
}

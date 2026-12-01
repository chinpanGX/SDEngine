#include "pch.h"

#include "RenderHardwareInterface/Buffer.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    Buffer::~Buffer() = default;

    Result<std::unique_ptr<Buffer>> Buffer::Create(Device& device, const BufferDesc& desc)
    {
        Check(desc.size_bytes > 0, "バッファの大きさが 0");
        Check(desc.stride == 0 || desc.size_bytes % desc.stride == 0, "バッファの大きさが要素の大きさの倍数でない");
        Check(desc.stride != 0 || desc.size_bytes % 4 == 0, "バイトアドレスバッファの大きさが 4 の倍数でない");

        D3D12_RESOURCE_DESC resource_desc = {};
        resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        resource_desc.Width = desc.size_bytes;
        resource_desc.Height = 1;
        resource_desc.DepthOrArraySize = 1;
        resource_desc.MipLevels = 1;
        resource_desc.Format = DXGI_FORMAT_UNKNOWN;
        resource_desc.SampleDesc.Count = 1;
        resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        const bool is_upload = desc.heap == BufferHeap::Upload;
        Check(!desc.allow_unordered_access || !is_upload, "アップロード用のバッファは UAV にできない");
        if (desc.allow_unordered_access)
        {
            resource_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        }
        Check(!desc.acceleration_structure || (!is_upload && desc.allow_unordered_access),
              "加速構造のバッファは、Default で allow_unordered_access が要る");
        // アップロード用のヒープは GENERIC_READ でしか作れない。
        D3D12_RESOURCE_STATES initial_state =
            is_upload ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COMMON;
        if (desc.acceleration_structure)
        {
            initial_state = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
        }
        auto allocation = device.GetMemoryAllocator().CreateResource(
            resource_desc, is_upload ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_DEFAULT, initial_state, nullptr);
        if (!allocation)
        {
            return std::unexpected(allocation.error());
        }

        std::unique_ptr<Buffer> buffer(new Buffer());
        buffer->allocation = std::move(*allocation);
        buffer->desc = desc;
        if (is_upload)
        {
            // CPU は書くだけで読まないので、読む範囲は空にする。
            const D3D12_RANGE read_range = {};
            void* mapped = nullptr;
            const HRESULT hr = buffer->allocation.GetResource()->Map(0, &read_range, &mapped);
            if (FAILED(hr))
            {
                return std::unexpected(hr);
            }
            buffer->mapped = static_cast<std::byte*>(mapped);
        }
        return buffer;
    }

    Result<void> Buffer::CreateSrv(DescriptorHeap& heap)
    {
        Check(!this->has_srv, "SRV を 2 回作った");
        const auto index = heap.AllocateResourceIndex();
        if (!index)
        {
            return std::unexpected(index.error());
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
        srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (this->desc.stride == 0)
        {
            srv.Format = DXGI_FORMAT_R32_TYPELESS;
            srv.Buffer.NumElements = static_cast<UINT>(this->desc.size_bytes / 4);
            srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        }
        else
        {
            srv.Format = DXGI_FORMAT_UNKNOWN;
            srv.Buffer.NumElements = static_cast<UINT>(this->desc.size_bytes / this->desc.stride);
            srv.Buffer.StructureByteStride = this->desc.stride;
        }

        Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
        Check(SUCCEEDED(this->allocation.GetResource()->GetDevice(IID_PPV_ARGS(&d3d12_device))),
              "GetDevice に失敗した");
        d3d12_device->CreateShaderResourceView(this->allocation.GetResource(), &srv, heap.GetResourceCpuHandle(*index));
        this->srv_index = *index;
        this->has_srv = true;
        return {};
    }

    Result<void> Buffer::CreateUav(DescriptorHeap& heap)
    {
        Check(this->desc.allow_unordered_access, "allow_unordered_access でないバッファに UAV を作った");
        Check(!this->has_uav, "UAV を 2 回作った");
        const auto index = heap.AllocateResourceIndex();
        if (!index)
        {
            return std::unexpected(index.error());
        }

        D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
        uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        if (this->desc.stride == 0)
        {
            uav.Format = DXGI_FORMAT_R32_TYPELESS;
            uav.Buffer.NumElements = static_cast<UINT>(this->desc.size_bytes / 4);
            uav.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
        }
        else
        {
            uav.Format = DXGI_FORMAT_UNKNOWN;
            uav.Buffer.NumElements = static_cast<UINT>(this->desc.size_bytes / this->desc.stride);
            uav.Buffer.StructureByteStride = this->desc.stride;
        }

        Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
        Check(SUCCEEDED(this->allocation.GetResource()->GetDevice(IID_PPV_ARGS(&d3d12_device))),
              "GetDevice に失敗した");
        d3d12_device->CreateUnorderedAccessView(this->allocation.GetResource(), nullptr, &uav,
                                                heap.GetResourceCpuHandle(*index));
        this->uav_index = *index;
        this->has_uav = true;
        return {};
    }

    DescriptorIndex Buffer::GetUavIndex() const noexcept
    {
        Check(this->has_uav, "UAV を作る前に番号を求めた");
        return this->uav_index;
    }

    DescriptorIndex Buffer::GetSrvIndex() const noexcept
    {
        Check(this->has_srv, "SRV を作る前に番号を求めた");
        return this->srv_index;
    }

    std::span<std::byte> Buffer::Map() const noexcept
    {
        Check(this->mapped != nullptr, "アップロード用でないバッファは Map できない");
        return std::span<std::byte>(this->mapped, static_cast<size_t>(this->desc.size_bytes));
    }

    ID3D12Resource* Buffer::GetResource() const noexcept
    {
        return this->allocation.GetResource();
    }

    uint64_t Buffer::GetGpuAddress() const noexcept
    {
        return this->allocation.GetResource()->GetGPUVirtualAddress();
    }

    uint64_t Buffer::GetSize() const noexcept
    {
        return this->desc.size_bytes;
    }

    const BufferDesc& Buffer::GetDesc() const noexcept
    {
        return this->desc;
    }
}

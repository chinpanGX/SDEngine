#include "pch.h"

#include "RenderHardwareInterface/Readback.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderHardwareInterface
{
    ReadbackBuffer::~ReadbackBuffer() = default;

    Result<std::unique_ptr<ReadbackBuffer>> ReadbackBuffer::Create(Device& device, const Texture& texture)
    {
        return Create(device, texture.GetWidth(), texture.GetHeight(), texture.GetFormat());
    }

    Result<std::unique_ptr<ReadbackBuffer>> ReadbackBuffer::Create(Device& device, uint32_t width, uint32_t height,
                                                                   Format format)
    {
        Check(width > 0 && height > 0, "読み戻しの大きさが 0");
        const uint32_t bytes_per_pixel = SDEngine::RenderHardwareInterface::GetBytesPerPixel(format);
        // コピー先の行は 256 バイトの境目にそろえる決まり（D3D12_TEXTURE_DATA_PITCH_ALIGNMENT）。
        const uint32_t row_bytes = width * bytes_per_pixel;
        const uint32_t row_pitch =
            (row_bytes + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
        const uint64_t size = static_cast<uint64_t>(row_pitch) * height;

        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
        std::unique_ptr<ReadbackBuffer> readback(new ReadbackBuffer());
        const HRESULT hr = device.GetD3D12Device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                                            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                                            IID_PPV_ARGS(&readback->buffer));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        readback->row_pitch = row_pitch;
        readback->width = width;
        readback->height = height;
        readback->bytes_per_pixel = bytes_per_pixel;
        return readback;
    }

    Result<std::unique_ptr<ReadbackBuffer>> ReadbackBuffer::CreateForBuffer(Device& device, uint64_t size_bytes)
    {
        Check(size_bytes > 0, "読み戻しの大きさが 0");
        Check(size_bytes <= UINT32_MAX, "バッファの読み戻しが 4 GiB 以上");
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size_bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
        std::unique_ptr<ReadbackBuffer> readback(new ReadbackBuffer());
        const HRESULT hr = device.GetD3D12Device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                                            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                                            IID_PPV_ARGS(&readback->buffer));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        // 1 行のバイト列として扱う（Read と ReadInto がそのまま使える）。
        readback->row_pitch = static_cast<uint32_t>(size_bytes);
        readback->width = static_cast<uint32_t>(size_bytes);
        readback->height = 1;
        readback->bytes_per_pixel = 1;
        readback->buffer_size = size_bytes;
        return readback;
    }

    Result<std::vector<uint8_t>> ReadbackBuffer::Read() const
    {
        std::vector<uint8_t> pixels(static_cast<uint64_t>(this->width) * this->bytes_per_pixel * this->height);
        const auto read = this->ReadInto(pixels);
        if (!read)
        {
            return std::unexpected(read.error());
        }
        return pixels;
    }

    Result<void> ReadbackBuffer::ReadInto(std::span<uint8_t> destination) const
    {
        const uint32_t row_bytes = this->width * this->bytes_per_pixel;
        if (destination.size() < static_cast<uint64_t>(row_bytes) * this->height)
        {
            return std::unexpected(E_INVALIDARG);
        }
        const uint64_t size = static_cast<uint64_t>(this->row_pitch) * this->height;
        const D3D12_RANGE read_range = {0, static_cast<SIZE_T>(size)};
        void* mapped = nullptr;
        const HRESULT hr = this->buffer->Map(0, &read_range, &mapped);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }

        const auto* source = static_cast<const uint8_t*>(mapped);
        for (uint32_t y = 0; y < this->height; ++y)
        {
            std::memcpy(destination.data() + static_cast<uint64_t>(y) * row_bytes,
                        source + static_cast<uint64_t>(y) * this->row_pitch, row_bytes);
        }

        // CPU は書いていないので、書いた範囲は空にする。
        const D3D12_RANGE written_range = {0, 0};
        this->buffer->Unmap(0, &written_range);
        return {};
    }

    Result<uint32_t> ReadbackBuffer::ReadPixel(uint32_t x, uint32_t y) const
    {
        if (x >= this->width || y >= this->height)
        {
            return std::unexpected(E_INVALIDARG);
        }
        const uint64_t offset =
            static_cast<uint64_t>(y) * this->row_pitch + static_cast<uint64_t>(x) * this->bytes_per_pixel;
        const uint32_t byte_count = std::min<uint32_t>(this->bytes_per_pixel, 4);
        // 読む 1 画素の範囲だけを CPU に見せる。
        const D3D12_RANGE read_range = {static_cast<SIZE_T>(offset), static_cast<SIZE_T>(offset + byte_count)};
        void* mapped = nullptr;
        const HRESULT hr = this->buffer->Map(0, &read_range, &mapped);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        const auto* source = static_cast<const uint8_t*>(mapped) + offset;
        uint32_t pixel = 0;
        for (uint32_t i = 0; i < byte_count; ++i)
        {
            pixel |= static_cast<uint32_t>(source[i]) << (8 * i);
        }
        const D3D12_RANGE written_range = {0, 0};
        this->buffer->Unmap(0, &written_range);
        return pixel;
    }

    ID3D12Resource* ReadbackBuffer::GetResource() const noexcept
    {
        return this->buffer.Get();
    }

    uint32_t ReadbackBuffer::GetRowPitch() const noexcept
    {
        return this->row_pitch;
    }

    uint32_t ReadbackBuffer::GetWidth() const noexcept
    {
        return this->width;
    }

    uint32_t ReadbackBuffer::GetHeight() const noexcept
    {
        return this->height;
    }

    uint32_t ReadbackBuffer::GetBytesPerPixel() const noexcept
    {
        return this->bytes_per_pixel;
    }

    uint64_t ReadbackBuffer::GetBufferSize() const noexcept
    {
        return this->buffer_size;
    }
}

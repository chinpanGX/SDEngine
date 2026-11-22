#include "pch.h"

#include "RenderHardwareInterface/UploadRingBuffer.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Fence.h"

namespace SDEngine::RenderHardwareInterface
{
    UploadRingBuffer::UploadRingBuffer(Fence& frame_fence, uint64_t size) : fence(frame_fence), ring(size)
    {
    }

    UploadRingBuffer::~UploadRingBuffer() = default;

    Result<std::unique_ptr<UploadRingBuffer>> UploadRingBuffer::Create(Device& device, uint64_t size)
    {
        Check(size > 0, "アップロードのリングの大きさが 0");

        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        auto allocation = device.GetMemoryAllocator().CreateResource(
            desc, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr);
        if (!allocation)
        {
            return std::unexpected(allocation.error());
        }

        std::unique_ptr<UploadRingBuffer> buffer(new UploadRingBuffer(device.GetFence(), size));
        buffer->allocation = std::move(*allocation);
        // CPU は書くだけで読まないので、読む範囲は空にする。
        const D3D12_RANGE read_range = {};
        void* mapped = nullptr;
        const HRESULT hr = buffer->allocation.GetResource()->Map(0, &read_range, &mapped);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        buffer->mapped = static_cast<std::byte*>(mapped);
        return buffer;
    }

    Result<UploadAllocation> UploadRingBuffer::Allocate(uint64_t size, uint64_t alignment)
    {
        for (;;)
        {
            if (const auto offset = this->ring.Allocate(size, alignment))
            {
                return UploadAllocation{
                    .data = std::span<std::byte>(this->mapped + *offset, static_cast<size_t>(size)),
                    .gpu_address = this->allocation.GetResource()->GetGPUVirtualAddress() + *offset,
                    .offset = *offset};
            }

            const auto oldest = this->ring.GetOldestRetiredFenceValue();
            Check(oldest.has_value(), "アップロードのリングが、1 フレームで使う量だけで足りない");
            const auto waited = this->fence.Wait(*oldest);
            if (!waited)
            {
                return std::unexpected(waited.error());
            }
            this->ring.Reclaim(this->fence.GetCompletedValue());
        }
    }

    void UploadRingBuffer::Retire(uint64_t fence_value)
    {
        this->ring.Retire(fence_value);
    }

    void UploadRingBuffer::Reclaim(uint64_t completed_fence_value)
    {
        this->ring.Reclaim(completed_fence_value);
    }

    ID3D12Resource* UploadRingBuffer::GetResource() const noexcept
    {
        return this->allocation.GetResource();
    }

    uint64_t UploadRingBuffer::GetSize() const noexcept
    {
        return this->ring.GetCapacity();
    }
}

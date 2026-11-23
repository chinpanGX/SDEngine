#include "pch.h"

#include "RenderHardwareInterface/TimestampQuery.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    TimestampQuery::~TimestampQuery() = default;

    Result<std::unique_ptr<TimestampQuery>> TimestampQuery::Create(Device& device, uint32_t queries_per_frame,
                                                                   uint32_t frame_count)
    {
        Check(queries_per_frame > 0 && frame_count > 0, "タイムスタンプの数かフレームの数が 0");
        std::unique_ptr<TimestampQuery> query(new TimestampQuery());
        query->queries_per_frame = queries_per_frame;
        query->frame_count = frame_count;

        ID3D12Device* d3d12_device = device.GetD3D12Device();
        const uint32_t total_count = queries_per_frame * frame_count;
        const D3D12_QUERY_HEAP_DESC heap_desc = {.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP, .Count = total_count};
        if (const HRESULT hr = d3d12_device->CreateQueryHeap(&heap_desc, IID_PPV_ARGS(&query->heap)); FAILED(hr))
        {
            return std::unexpected(hr);
        }

        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = static_cast<uint64_t>(total_count) * sizeof(uint64_t);
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_HEAP_PROPERTIES heap_properties = {.Type = D3D12_HEAP_TYPE_READBACK};
        if (const HRESULT hr = d3d12_device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc,
                                                                     D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                                     IID_PPV_ARGS(&query->readback));
            FAILED(hr))
        {
            return std::unexpected(hr);
        }

        UINT64 frequency = 0;
        if (const HRESULT hr = device.GetDirectQueue()->GetTimestampFrequency(&frequency); FAILED(hr))
        {
            return std::unexpected(hr);
        }
        query->frequency = frequency;
        return query;
    }

    void TimestampQuery::Write(CommandList& commands, uint32_t slot, uint32_t index)
    {
        Check(slot < this->frame_count && index < this->queries_per_frame, "タイムスタンプの番号が範囲の外");
        commands.GetD3D12CommandList()->EndQuery(this->heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                                                 slot * this->queries_per_frame + index);
    }

    void TimestampQuery::Resolve(CommandList& commands, uint32_t slot, uint32_t count)
    {
        Check(slot < this->frame_count && count <= this->queries_per_frame, "タイムスタンプの数が範囲の外");
        if (count == 0)
        {
            return;
        }
        const uint32_t first = slot * this->queries_per_frame;
        commands.GetD3D12CommandList()->ResolveQueryData(this->heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, first, count,
                                                         this->readback.Get(),
                                                         static_cast<uint64_t>(first) * sizeof(uint64_t));
    }

    Result<void> TimestampQuery::ReadTicks(uint32_t slot, std::span<uint64_t> ticks) const
    {
        Check(slot < this->frame_count && ticks.size() <= this->queries_per_frame,
              "タイムスタンプの読み出しが範囲の外");
        if (ticks.empty())
        {
            return {};
        }
        const uint64_t offset = static_cast<uint64_t>(slot) * this->queries_per_frame * sizeof(uint64_t);
        const D3D12_RANGE read_range = {static_cast<SIZE_T>(offset),
                                        static_cast<SIZE_T>(offset + ticks.size() * sizeof(uint64_t))};
        void* mapped = nullptr;
        if (const HRESULT hr = this->readback->Map(0, &read_range, &mapped); FAILED(hr))
        {
            return std::unexpected(hr);
        }
        std::memcpy(ticks.data(), static_cast<const uint8_t*>(mapped) + offset, ticks.size() * sizeof(uint64_t));
        // CPU は書いていないので、書いた範囲は空にする。
        const D3D12_RANGE written_range = {0, 0};
        this->readback->Unmap(0, &written_range);
        return {};
    }

    uint64_t TimestampQuery::GetFrequency() const noexcept
    {
        return this->frequency;
    }

    uint32_t TimestampQuery::GetQueriesPerFrame() const noexcept
    {
        return this->queries_per_frame;
    }

    uint32_t TimestampQuery::GetFrameCount() const noexcept
    {
        return this->frame_count;
    }
}

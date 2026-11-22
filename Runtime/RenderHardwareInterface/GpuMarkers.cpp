#include "pch.h"

#include "RenderHardwareInterface/GpuMarkers.h"

#include "RenderHardwareInterface/CommandList.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        constexpr uint32_t INITIAL_RECORD_CAPACITY = 256;
    }

    GpuMarkers::GpuMarkers()
    {
        this->records.reserve(INITIAL_RECORD_CAPACITY);
    }

    void GpuMarkers::Begin(CommandList& commands, std::string_view name)
    {
        if (this->record_count == this->records.size())
        {
            this->records.emplace_back();
        }
        GpuMarkerRecord& record = this->records[this->record_count];
        ++this->record_count;
        record.kind = GpuMarkerKind::Begin;
        // 前のフレームの容量を使うので確保しない。
        record.name.assign(name);
        // string_view は \0 で終わる保証が無く、PIX の "%s" は終わりまで読むので、記録の枠の std::string を渡す。
        PIXBeginEvent(commands.GetD3D12CommandList(), PIX_COLOR_DEFAULT, "%s", record.name.c_str());
    }

    void GpuMarkers::End(CommandList& commands)
    {
        if (this->record_count == this->records.size())
        {
            this->records.emplace_back();
        }
        GpuMarkerRecord& record = this->records[this->record_count];
        ++this->record_count;
        record.kind = GpuMarkerKind::End;
        record.name.clear();
        PIXEndEvent(commands.GetD3D12CommandList());
    }

    std::span<const GpuMarkerRecord> GpuMarkers::GetRecords() const noexcept
    {
        return std::span<const GpuMarkerRecord>(this->records.data(), this->record_count);
    }

    void GpuMarkers::ClearRecords() noexcept
    {
        this->record_count = 0;
    }
}

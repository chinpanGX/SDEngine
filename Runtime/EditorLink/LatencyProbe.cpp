#include "pch.h"

#include "EditorLink/LatencyProbe.h"

#include <algorithm>

#include <nlohmann/json.hpp>

namespace SDEngine::EditorLink
{
    LatencyProbe::LatencyProbe(uint32_t capacity_count) : capacity(capacity_count)
    {
        // 毎フレームの確保をしないよう、先に確保する（D-ENG-37）。
        this->samples.reserve(capacity_count);
    }

    void LatencyProbe::OnChangeApplied(int32_t seq, int32_t frame)
    {
        if (this->IsFull())
        {
            return;
        }
        if (this->pending)
        {
            ++this->dropped;
            return;
        }
        this->pending = true;
        this->pending_seq = seq;
        this->pending_frame = frame;
    }

    void LatencyProbe::OnPixelRead(int32_t frame, bool changed_from_before)
    {
        if (!this->pending || frame < this->pending_frame || !changed_from_before)
        {
            return;
        }
        this->samples.push_back({.seq = this->pending_seq,
                                 .applied_frame = this->pending_frame,
                                 .presented_frame = frame,
                                 .delay_frames = frame - this->pending_frame});
        this->pending = false;
    }

    std::span<const LatencySample> LatencyProbe::GetSamples() const noexcept
    {
        return this->samples;
    }

    bool LatencyProbe::IsFull() const noexcept
    {
        return this->samples.size() >= this->capacity;
    }

    bool LatencyProbe::HasPending() const noexcept
    {
        return this->pending;
    }

    uint32_t LatencyProbe::GetDroppedCount() const noexcept
    {
        return this->dropped;
    }

    std::optional<double> LatencyProbe::GetMedianDelay() const
    {
        std::vector<int32_t> delays;
        delays.reserve(this->samples.size());
        for (const LatencySample& sample : this->samples)
        {
            delays.push_back(sample.delay_frames);
        }
        return ComputeMedian(delays);
    }

    std::optional<double> LatencyProbe::ComputeMedian(std::span<const int32_t> values)
    {
        if (values.empty())
        {
            return std::nullopt;
        }
        std::vector<int32_t> sorted(values.begin(), values.end());
        std::ranges::sort(sorted);
        const uint32_t count = static_cast<uint32_t>(sorted.size());
        const uint32_t middle = count / 2;
        if (count % 2 == 1)
        {
            return static_cast<double>(sorted[middle]);
        }
        return (static_cast<double>(sorted[middle - 1]) + static_cast<double>(sorted[middle])) / 2.0;
    }

    std::string LatencyProbe::ToJson() const
    {
        nlohmann::json json;
        nlohmann::json list = nlohmann::json::array();
        for (const LatencySample& sample : this->samples)
        {
            list.push_back({{"seq", sample.seq},
                            {"n0", sample.applied_frame},
                            {"n1", sample.presented_frame},
                            {"delay", sample.delay_frames}});
        }
        json["samples"] = std::move(list);
        const std::optional<double> median = this->GetMedianDelay();
        json["median"] = median ? nlohmann::json(*median) : nlohmann::json(nullptr);
        json["dropped"] = this->dropped;
        return json.dump();
    }
}

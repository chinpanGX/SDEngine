#include "pch.h"

#include "Core/FrameStats.h"

#include "Core/Assert.h"

namespace SDEngine
{
    FrameStats::FrameStats(uint32_t history_length) : history_length(history_length)
    {
        SDEngine::Check(history_length > 0, "FrameStats の履歴の長さは 1 以上");
        // 作るときに確保し、AddFrame では確保しない（D-ENG-37）。
        this->cpu.values.assign(static_cast<size_t>(history_length) * 2, 0.0f);
        this->gpu.values.assign(static_cast<size_t>(history_length) * 2, 0.0f);
    }

    void FrameStats::AddFrame(const FrameSample& sample)
    {
        this->Push(this->cpu, sample.cpu_milliseconds);
        this->Push(this->gpu, sample.gpu_milliseconds);
        this->last_cpu = sample.cpu_milliseconds;
        this->last_gpu = sample.gpu_milliseconds;
    }

    float FrameStats::GetFps() const
    {
        if (this->cpu.count == 0)
        {
            return 0.0f;
        }
        const double average = this->cpu.sum / static_cast<double>(this->cpu.count);
        return average > 0.0 ? static_cast<float>(1000.0 / average) : 0.0f;
    }

    float FrameStats::GetCpuMilliseconds() const
    {
        return this->last_cpu;
    }

    float FrameStats::GetGpuMilliseconds() const
    {
        return this->last_gpu;
    }

    uint32_t FrameStats::GetHistoryLength() const
    {
        return this->history_length;
    }

    std::span<const float> FrameStats::GetCpuHistory() const
    {
        return this->Ordered(this->cpu);
    }

    std::span<const float> FrameStats::GetGpuHistory() const
    {
        return this->Ordered(this->gpu);
    }

    void FrameStats::Push(Ring& ring, float value) const
    {
        const uint32_t length = this->history_length;
        if (ring.count == length)
        {
            ring.sum -= static_cast<double>(ring.values[ring.head]);
        }
        else
        {
            ++ring.count;
        }
        ring.sum += static_cast<double>(value);
        ring.values[ring.head] = value;
        ring.values[ring.head + length] = value;
        ring.head = (ring.head + 1) % length;
    }

    std::span<const float> FrameStats::Ordered(const Ring& ring) const
    {
        const uint32_t end = ring.head + this->history_length;
        return std::span<const float>(ring.values).subspan(end - ring.count, ring.count);
    }
}

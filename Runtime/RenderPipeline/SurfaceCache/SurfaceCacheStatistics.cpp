#include "pch.h"

#include "RenderPipeline/SurfaceCache/SurfaceCacheStatistics.h"

#include <span>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"

namespace SDEngine::RenderPipeline
{
    Result<std::unique_ptr<SurfaceCacheStatistics>> SurfaceCacheStatistics::Create(
        RenderHardwareInterface::Device& device, uint32_t frame_count)
    {
        std::unique_ptr<SurfaceCacheStatistics> statistics(new SurfaceCacheStatistics());
        for (uint32_t i = 0; i < frame_count; ++i)
        {
            auto readback =
                RenderHardwareInterface::ReadbackBuffer::CreateForBuffer(device, COUNTER_COUNT * sizeof(uint32_t));
            if (!readback)
            {
                return std::unexpected(readback.error());
            }
            statistics->slots.push_back(std::move(*readback));
        }
        statistics->filled.assign(frame_count, false);
        return statistics;
    }

    SurfaceCacheStatistics::~SurfaceCacheStatistics() = default;

    Result<void> SurfaceCacheStatistics::Update()
    {
        if (this->slots.empty() || !this->filled[this->next])
        {
            return {};
        }
        // 毎フレーム呼ぶので、読み先は持っている配列にしてヒープ確保をしない（NFR-11）。
        auto bytes = std::span<uint8_t>(reinterpret_cast<uint8_t*>(this->counters.data()),
                                        this->counters.size() * sizeof(uint32_t));
        if (auto read = this->slots[this->next]->ReadInto(bytes); !read)
        {
            return std::unexpected(read.error());
        }
        this->used_patches = this->counters[0];
        this->patch_capacity = this->recorded_capacity;
        return {};
    }

    void SurfaceCacheStatistics::Record(RenderHardwareInterface::CommandList& commands, SurfaceCache& cache)
    {
        this->Record(commands, cache, false);
    }

    void SurfaceCacheStatistics::RecordFromCopySource(RenderHardwareInterface::CommandList& commands,
                                                      SurfaceCache& cache)
    {
        this->Record(commands, cache, true);
    }

    void SurfaceCacheStatistics::Record(RenderHardwareInterface::CommandList& commands, SurfaceCache& cache,
                                        bool is_copy_source)
    {
        if (this->slots.empty())
        {
            return;
        }
        if (is_copy_source)
        {
            commands.CopyBufferToReadbackFromCopySource(cache.GetCounterBuffer(), *this->slots[this->next]);
        }
        else
        {
            commands.CopyBufferToReadback(cache.GetCounterBuffer(), *this->slots[this->next]);
        }
        this->filled[this->next] = true;
        this->recorded_capacity = cache.GetPatchCapacity();
        this->next = (this->next + 1) % static_cast<uint32_t>(this->slots.size());
    }
}

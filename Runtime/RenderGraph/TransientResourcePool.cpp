#include "pch.h"

#include <ranges>

#include "RenderGraph/TransientResourcePool.h"

#include "Core/Assert.h"
#include "RenderGraph/TransientAllocator.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderGraph
{
    namespace Rhi = RenderHardwareInterface;

    TransientResourcePool::TransientResourcePool(Rhi::Device& device_in, Rhi::DescriptorHeap& heap_in)
        : device(device_in), heap(heap_in)
    {
    }

    Result<std::unique_ptr<TransientResourcePool>> TransientResourcePool::Create(Rhi::Device& device,
                                                                                 Rhi::DescriptorHeap& heap)
    {
        return std::unique_ptr<TransientResourcePool>(new TransientResourcePool(device, heap));
    }

    TransientResourcePool::~TransientResourcePool()
    {
        // 呼び出し側が、GPU の使い終わりを待ってから壊す前提。
        this->RetireLive();
    }

    void TransientResourcePool::RetireLive()
    {
        for (Entry& entry : this->live.entries)
        {
            // SRV の番号は、使っていた最後のフレームの完了まで、ヒープが再利用しない。
            this->heap.FreeResourceIndex(entry.srv_index, this->last_use_fence_value);
        }
        if (!this->live.entries.empty())
        {
            this->retired.push_back({.generation = std::move(this->live), .fence_value = this->last_use_fence_value});
        }
        // 途中で失敗した作り直しが残したヒープも、ここで捨てる。
        this->live = {};
    }

    void TransientResourcePool::SetAliasingEnabled(bool enabled) noexcept
    {
        this->aliasing_enabled = enabled;
    }

    bool TransientResourcePool::IsAliasingEnabled() const noexcept
    {
        return this->aliasing_enabled;
    }

    Result<void> TransientResourcePool::Prepare(std::span<const TextureDesc> descs,
                                                std::span<const TransientLifetime> lifetimes)
    {
        Check(descs.size() == lifetimes.size(), "トランジェントの記述子と寿命の数が違う");
        const std::vector<Entry>& entries = this->live.entries;
        if (this->built_with_aliasing == this->aliasing_enabled && descs.size() == entries.size() &&
            std::ranges::equal(descs, entries, {}, {}, &Entry::desc) &&
            std::ranges::equal(lifetimes, entries, {}, {}, &Entry::lifetime))
        {
            return {};
        }

        this->RetireLive();
        this->aliasing_savings_bytes = 0;
        if (descs.empty())
        {
            this->built_with_aliasing = this->aliasing_enabled;
            ++this->rebuild_count;
            return {};
        }

        std::vector<Detail::TransientRequest> requests;
        requests.reserve(descs.size());
        for (const auto& [index, desc] : std::views::enumerate(descs))
        {
            const Rhi::ResourceAllocationInfo info =
                Rhi::Texture::GetRenderTargetAllocationInfo(this->device, desc.width, desc.height, desc.format);
            // エイリアスなしは、全フレームにわたって使うことにして、どれとも範囲を重ねない。
            const TransientLifetime lifetime =
                this->aliasing_enabled ? lifetimes[index] : TransientLifetime{.first = 0, .last = 0xFFFFFFFEu};
            requests.push_back({.size = info.size, .alignment = info.alignment, .lifetime = lifetime});
        }
        const Detail::TransientLayout layout = Detail::AssignTransientMemory(requests);

        auto memory = this->device.GetMemoryAllocator().AllocateHeapMemory(
            layout.heap_size, layout.heap_alignment, Rhi::HeapContent::RenderTargetAndDepthTextures);
        if (!memory)
        {
            return std::unexpected(memory.error());
        }
        this->live.heap = std::move(*memory);

        this->live.entries.reserve(descs.size());
        for (const auto& [index, desc] : std::views::enumerate(descs))
        {
            auto texture =
                Rhi::Texture::CreatePlacedRenderTarget(this->device, this->live.heap, layout.offsets[index], desc.width,
                                                       desc.height, desc.format, desc.clear_color);
            if (!texture)
            {
                return std::unexpected(texture.error());
            }
            if (const auto srv = (*texture)->CreateSrv(this->heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            const Rhi::DescriptorIndex srv_index = (*texture)->GetSrvIndex();
            this->live.entries.push_back({.texture = std::move(*texture),
                                          .desc = desc,
                                          .lifetime = lifetimes[index],
                                          .placement = {.heap = this->live.heap.GetHeap(),
                                                        .offset = layout.offsets[index],
                                                        .size = requests[index].size},
                                          .srv_index = srv_index});
        }
        this->FindAliasing();

        uint64_t total_size = 0;
        for (const Detail::TransientRequest& request : requests)
        {
            total_size += request.size;
        }
        this->aliasing_savings_bytes = total_size > layout.heap_size ? total_size - layout.heap_size : 0;
        this->built_with_aliasing = this->aliasing_enabled;
        ++this->rebuild_count;
        return {};
    }

    void TransientResourcePool::FindAliasing()
    {
        for (const auto& [index, entry] : std::views::enumerate(this->live.entries))
        {
            entry.shares_memory = false;
            entry.predecessors.clear();
            for (const auto& [other_index, other] : std::views::enumerate(this->live.entries))
            {
                const bool overlaps = entry.placement.offset < other.placement.offset + other.placement.size &&
                                      other.placement.offset < entry.placement.offset + entry.placement.size;
                if (index == other_index || !overlaps)
                {
                    continue;
                }
                entry.shares_memory = true;
                if (other.lifetime.last < entry.lifetime.first)
                {
                    entry.predecessors.push_back(static_cast<uint32_t>(other_index));
                }
            }
        }
    }

    Rhi::Texture& TransientResourcePool::GetTexture(uint32_t index) const
    {
        Check(index < this->live.entries.size(), "用意していないトランジェントのリソースを求めた");
        return *this->live.entries[index].texture;
    }

    Rhi::DescriptorIndex TransientResourcePool::GetSrvIndex(uint32_t index) const
    {
        Check(index < this->live.entries.size(), "用意していないトランジェントのリソースを求めた");
        return this->live.entries[index].srv_index;
    }

    TransientPlacement TransientResourcePool::GetPlacement(uint32_t index) const
    {
        Check(index < this->live.entries.size(), "用意していないトランジェントのリソースを求めた");
        return this->live.entries[index].placement;
    }

    bool TransientResourcePool::SharesMemory(uint32_t index) const
    {
        Check(index < this->live.entries.size(), "用意していないトランジェントのリソースを求めた");
        return this->live.entries[index].shares_memory;
    }

    std::span<const uint32_t> TransientResourcePool::GetAliasedPredecessors(uint32_t index) const
    {
        Check(index < this->live.entries.size(), "用意していないトランジェントのリソースを求めた");
        return this->live.entries[index].predecessors;
    }

    uint64_t TransientResourcePool::GetAliasingSavingsBytes() const noexcept
    {
        return this->aliasing_savings_bytes;
    }

    void TransientResourcePool::SetLastUseFenceValue(uint64_t fence_value) noexcept
    {
        this->last_use_fence_value = fence_value;
    }

    void TransientResourcePool::Collect(uint64_t completed_fence_value)
    {
        std::erase_if(this->retired, [completed_fence_value](const RetiredGeneration& retired_generation) {
            return retired_generation.fence_value <= completed_fence_value;
        });
    }

    uint32_t TransientResourcePool::GetLiveCount() const noexcept
    {
        return static_cast<uint32_t>(this->live.entries.size());
    }

    uint32_t TransientResourcePool::GetRetiredCount() const noexcept
    {
        size_t count = 0;
        for (const RetiredGeneration& retired_generation : this->retired)
        {
            count += retired_generation.generation.entries.size();
        }
        return static_cast<uint32_t>(count);
    }

    uint32_t TransientResourcePool::GetRebuildCount() const noexcept
    {
        return this->rebuild_count;
    }
}

#include "pch.h"

#include "RenderGraph/TransientResourcePool.h"

#include "Core/Assert.h"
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
        this->RetireLiveEntries();
    }

    void TransientResourcePool::RetireLiveEntries()
    {
        for (Entry& entry : this->live)
        {
            // SRV の番号は、使っていた最後のフレームの完了まで、ヒープが再利用しない。
            this->heap.FreeResourceIndex(entry.srv_index, this->last_use_fence_value);
            this->retired.push_back({.entry = std::move(entry), .fence_value = this->last_use_fence_value});
        }
        this->live.clear();
    }

    Result<void> TransientResourcePool::Prepare(std::span<const TextureDesc> descs)
    {
        if (descs.size() == this->live.size() && std::ranges::equal(descs, this->live, {}, {}, &Entry::desc))
        {
            return {};
        }

        this->RetireLiveEntries();
        this->live.reserve(descs.size());
        for (const TextureDesc& desc : descs)
        {
            auto texture =
                Rhi::Texture::CreateRenderTarget(this->device, desc.width, desc.height, desc.format, desc.clear_color);
            if (!texture)
            {
                return std::unexpected(texture.error());
            }
            if (const auto srv = (*texture)->CreateSrv(this->heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            const Rhi::DescriptorIndex srv_index = (*texture)->GetSrvIndex();
            this->live.push_back({.texture = std::move(*texture), .desc = desc, .srv_index = srv_index});
        }
        ++this->rebuild_count;
        return {};
    }

    Rhi::Texture& TransientResourcePool::GetTexture(uint32_t index) const
    {
        Check(index < this->live.size(), "用意していないトランジェントのリソースを求めた");
        return *this->live[index].texture;
    }

    Rhi::DescriptorIndex TransientResourcePool::GetSrvIndex(uint32_t index) const
    {
        Check(index < this->live.size(), "用意していないトランジェントのリソースを求めた");
        return this->live[index].srv_index;
    }

    void TransientResourcePool::SetLastUseFenceValue(uint64_t fence_value) noexcept
    {
        this->last_use_fence_value = fence_value;
    }

    void TransientResourcePool::Collect(uint64_t completed_fence_value)
    {
        std::erase_if(this->retired, [completed_fence_value](const RetiredEntry& retired_entry) {
            return retired_entry.fence_value <= completed_fence_value;
        });
    }

    uint32_t TransientResourcePool::GetLiveCount() const noexcept
    {
        return static_cast<uint32_t>(this->live.size());
    }

    uint32_t TransientResourcePool::GetRetiredCount() const noexcept
    {
        return static_cast<uint32_t>(this->retired.size());
    }

    uint32_t TransientResourcePool::GetRebuildCount() const noexcept
    {
        return this->rebuild_count;
    }
}

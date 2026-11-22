#include "pch.h"

#include "RenderHardwareInterface/FrameResources.h"

#include <algorithm>
#include <format>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandAllocatorPool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Fence.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"

namespace SDEngine::RenderHardwareInterface
{
    FrameResources::FrameResources(Device& owner) : device(owner)
    {
    }

    FrameResources::~FrameResources()
    {
        // 記録の途中（BeginFrame のあとで EndFrame がない）なら、コマンドリストは実行されていない。
        // 閉じてから捨てる（開いたまま壊さない）。実行はしないので、そのフレームの信号は出ない。
        if (this->is_recording)
        {
            this->is_recording = false;
            if (const auto ended = this->commands->End(); !ended)
            {
                LogError(std::format("フレームを壊す前のコマンドリストを閉じるのに失敗した: 0x{:08X}",
                                     static_cast<uint32_t>(ended.error())));
            }
        }
        // GPU が使っているリソース（コマンドアロケータ、アップロードのリング）を先に壊さないよう、
        // 最後に出した信号まで待つ。失敗しても壊す処理は続ける（Device::~Device と同じ）。
        const uint64_t last_value = this->frame_fence_values.empty() ? 0 : std::ranges::max(this->frame_fence_values);
        if (last_value != 0)
        {
            if (const auto waited = this->device.GetFence().Wait(last_value); !waited)
            {
                LogError(std::format("フレームを壊す前の GPU の待ちに失敗した: 0x{:08X}",
                                     static_cast<uint32_t>(waited.error())));
            }
        }
    }

    Result<std::unique_ptr<FrameResources>> FrameResources::Create(Device& device, uint32_t frame_count)
    {
        Check(frame_count >= MIN_FRAME_COUNT && frame_count <= MAX_FRAME_COUNT,
              "フレーム・イン・フライトの数は 2 か 3（D-ENG-09）");

        std::unique_ptr<FrameResources> frames(new FrameResources(device));
        auto commands = CommandList::Create(device);
        if (!commands)
        {
            return std::unexpected(commands.error());
        }
        frames->commands = std::move(*commands);

        auto allocator_pool = CommandAllocatorPool::Create(*device.GetD3D12Device(), frame_count + 1);
        if (!allocator_pool)
        {
            return std::unexpected(allocator_pool.error());
        }
        frames->allocator_pool = std::move(*allocator_pool);

        auto upload_ring = UploadRingBuffer::Create(device);
        if (!upload_ring)
        {
            return std::unexpected(upload_ring.error());
        }
        frames->upload_ring = std::move(*upload_ring);

        frames->frame_fence_values.assign(frame_count, 0);
        return frames;
    }

    Result<void> FrameResources::BeginFrame()
    {
        Check(!this->is_recording, "BeginFrame を続けて呼んだ（EndFrame を先に呼ぶ）");

        Fence& fence = this->device.GetFence();
        const uint64_t slot_fence_value = this->frame_fence_values[this->frame_index];
        if (const auto waited = fence.Wait(slot_fence_value); !waited)
        {
            return std::unexpected(waited.error());
        }
        const uint64_t completed = fence.GetCompletedValue();
        this->upload_ring->Reclaim(completed);

        auto allocator = this->allocator_pool->Acquire(completed);
        if (!allocator)
        {
            return std::unexpected(allocator.error());
        }
        this->current_allocator = std::move(*allocator);
        if (const auto begun = this->commands->Begin(*this->current_allocator.Get()); !begun)
        {
            return std::unexpected(begun.error());
        }
        this->is_recording = true;
        return {};
    }

    Result<void> FrameResources::EndFrame()
    {
        Check(this->is_recording, "EndFrame の前に BeginFrame を呼ぶ");
        this->is_recording = false;

        if (const auto ended = this->commands->End(); !ended)
        {
            return std::unexpected(ended.error());
        }
        ID3D12CommandQueue* queue = this->device.GetDirectQueue();
        ID3D12CommandList* lists[] = {this->commands->GetD3D12CommandList()};
        queue->ExecuteCommandLists(1, lists);

        const auto signaled = this->device.GetFence().Signal(*queue);
        if (!signaled)
        {
            return std::unexpected(signaled.error());
        }
        this->allocator_pool->Release(std::move(this->current_allocator), *signaled);
        this->upload_ring->Retire(*signaled);
        this->frame_fence_values[this->frame_index] = *signaled;
        this->frame_index = (this->frame_index + 1) % this->GetFrameCount();
        return {};
    }

    Result<void> FrameResources::WaitIdle()
    {
        if (const auto waited = this->device.WaitForIdle(); !waited)
        {
            return std::unexpected(waited.error());
        }
        this->upload_ring->Reclaim(this->device.GetFence().GetCompletedValue());
        return {};
    }

    CommandList& FrameResources::GetCommandList() noexcept
    {
        return *this->commands;
    }

    UploadRingBuffer& FrameResources::GetUploadRing() noexcept
    {
        return *this->upload_ring;
    }

    uint32_t FrameResources::GetFrameCount() const noexcept
    {
        return static_cast<uint32_t>(this->frame_fence_values.size());
    }

    uint64_t FrameResources::GetFrameFenceValue() const noexcept
    {
        return this->device.GetFence().GetNextSignalValue();
    }

    uint64_t FrameResources::GetCompletedFenceValue() const
    {
        return this->device.GetFence().GetCompletedValue();
    }
}

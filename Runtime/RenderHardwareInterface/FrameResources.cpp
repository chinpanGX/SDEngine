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
#include "RenderHardwareInterface/QueueKind.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        // キューの切り替え 1 回で予約する区切りの数の上限（コンピュートの投入、グラフィックスの投入、待ち合わせ）。
        constexpr uint32_t PENDING_SUBMITS_PER_QUEUE_SWITCH = 3;
    }

    FrameResources::FrameResources(Device& owner) : device(owner)
    {
    }

    FrameResources::~FrameResources()
    {
        if (this->is_compute_recording)
        {
            this->is_compute_recording = false;
            if (const auto ended = this->compute_commands->End(); !ended)
            {
                LogError(std::format("フレームを壊す前のコンピュートのコマンドリストを閉じるのに失敗した: 0x{:08X}",
                                     static_cast<uint32_t>(ended.error())));
            }
        }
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
              "フレーム・イン・フライトの数は 2 か 3");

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

        auto compute_commands = CommandList::Create(device, QueueKind::Compute);
        if (!compute_commands)
        {
            return std::unexpected(compute_commands.error());
        }
        frames->compute_commands = std::move(*compute_commands);
        auto compute_allocator_pool =
            CommandAllocatorPool::Create(*device.GetD3D12Device(), frame_count + 1, QueueKind::Compute);
        if (!compute_allocator_pool)
        {
            return std::unexpected(compute_allocator_pool.error());
        }
        frames->compute_allocator_pool = std::move(*compute_allocator_pool);
        auto graphics_to_compute = Fence::Create(*device.GetD3D12Device());
        if (!graphics_to_compute)
        {
            return std::unexpected(graphics_to_compute.error());
        }
        frames->graphics_to_compute = std::move(*graphics_to_compute);
        auto compute_to_graphics = Fence::Create(*device.GetD3D12Device());
        if (!compute_to_graphics)
        {
            return std::unexpected(compute_to_graphics.error());
        }
        frames->compute_to_graphics = std::move(*compute_to_graphics);

        auto upload_ring = UploadRingBuffer::Create(device);
        if (!upload_ring)
        {
            return std::unexpected(upload_ring.error());
        }
        frames->upload_ring = std::move(*upload_ring);

        frames->frame_fence_values.assign(frame_count, 0);
        frames->pending.reserve(static_cast<size_t>(ESTIMATED_QUEUE_SWITCHES_PER_FRAME) *
                                PENDING_SUBMITS_PER_QUEUE_SWITCH);
        return frames;
    }

    Result<void> FrameResources::BeginFrame()
    {
        Check(!this->is_recording, "BeginFrame を続けて呼んだ（EndFrame を先に呼ぶ）");
        // 前のフレームが EndFrame の途中で失敗すると、予約が残る。古いリストを送り直さないよう捨てる。
        this->pending.clear();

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
        // 直接キューが、フレームの信号の前に、このフレームのコンピュートの仕事を待つ。
        if (const auto joined = this->SubmitComputeForGraphics(); !joined)
        {
            return std::unexpected(joined.error());
        }
        this->is_recording = false;

        if (const auto ended = this->commands->End(); !ended)
        {
            return std::unexpected(ended.error());
        }
        if (const auto submitted = this->SubmitPending(); !submitted)
        {
            return std::unexpected(submitted.error());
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
        if (this->current_compute_allocator)
        {
            this->compute_allocator_pool->Release(std::move(this->current_compute_allocator), *signaled);
        }
        this->upload_ring->Retire(*signaled);
        this->frame_fence_values[this->frame_index] = *signaled;
        this->frame_index = (this->frame_index + 1) % this->GetFrameCount();
        return {};
    }

    Result<CommandList*> FrameResources::GetComputeCommandList()
    {
        Check(this->is_recording, "コンピュートのリストは BeginFrame から EndFrame までのあいだに使う");
        if (!this->current_compute_allocator)
        {
            auto allocator = this->compute_allocator_pool->Acquire(this->device.GetFence().GetCompletedValue());
            if (!allocator)
            {
                return std::unexpected(allocator.error());
            }
            this->current_compute_allocator = std::move(*allocator);
            if (const auto begun = this->compute_commands->Begin(*this->current_compute_allocator.Get()); !begun)
            {
                return std::unexpected(begun.error());
            }
            this->compute_commands->SetBarrierMode(this->commands->GetBarrierMode());
            this->is_compute_recording = true;
        }
        else if (!this->is_compute_recording)
        {
            // 閉じたリストは EndFrame まで実行しないので、次のリストに続ける。
            if (const auto restarted = this->compute_commands->Restart(*this->current_compute_allocator.Get());
                !restarted)
            {
                return std::unexpected(restarted.error());
            }
            this->is_compute_recording = true;
        }
        this->has_compute_commands = true;
        return this->compute_commands.get();
    }

    Result<void> FrameResources::FlushComputeCommands()
    {
        if (!this->is_compute_recording)
        {
            return {};
        }
        this->is_compute_recording = false;
        if (const auto ended = this->compute_commands->End(); !ended)
        {
            return std::unexpected(ended.error());
        }
        if (!this->has_compute_commands)
        {
            return {};
        }
        this->has_compute_commands = false;
        this->pending.push_back({PendingKind::ExecuteCompute, this->compute_commands->GetD3D12CommandList()});
        this->has_unjoined_compute = true;
        return {};
    }

    Result<void> FrameResources::FlushGraphicsCommands()
    {
        if (const auto ended = this->commands->End(); !ended)
        {
            return std::unexpected(ended.error());
        }
        this->pending.push_back({PendingKind::ExecuteGraphics, this->commands->GetD3D12CommandList()});
        return this->commands->Restart(*this->current_allocator.Get());
    }

    Result<void> FrameResources::SubmitPending()
    {
        ID3D12CommandQueue* direct = this->device.GetDirectQueue();
        ID3D12CommandQueue* compute = this->device.GetComputeQueue();
        for (const PendingSubmit& submit : this->pending)
        {
            switch (submit.kind)
            {
            case PendingKind::ExecuteGraphics:
                direct->ExecuteCommandLists(1, &submit.list);
                break;
            case PendingKind::ExecuteCompute:
                compute->ExecuteCommandLists(1, &submit.list);
                break;
            case PendingKind::ComputeWaitsGraphics:
            case PendingKind::GraphicsWaitsCompute: {
                const bool compute_waits = submit.kind == PendingKind::ComputeWaitsGraphics;
                Fence& fence = compute_waits ? *this->graphics_to_compute : *this->compute_to_graphics;
                const auto signaled = fence.Signal(compute_waits ? *direct : *compute);
                if (!signaled)
                {
                    return std::unexpected(signaled.error());
                }
                if (const auto waited = fence.GpuWait(compute_waits ? *compute : *direct, *signaled); !waited)
                {
                    return std::unexpected(waited.error());
                }
                break;
            }
            }
        }
        this->pending.clear();
        return {};
    }

    Result<void> FrameResources::SubmitGraphicsForCompute()
    {
        Check(this->is_recording, "SubmitGraphicsForCompute は BeginFrame から EndFrame までのあいだに呼ぶ");
        // Wait はそのあとに投入した仕事だけを止める。記録済みのコンピュートを先に出し、待たせずに走らせる。
        if (const auto flushed = this->FlushComputeCommands(); !flushed)
        {
            return std::unexpected(flushed.error());
        }
        if (const auto flushed = this->FlushGraphicsCommands(); !flushed)
        {
            return std::unexpected(flushed.error());
        }
        this->pending.push_back({PendingKind::ComputeWaitsGraphics, nullptr});
        return {};
    }

    Result<void> FrameResources::SubmitComputeForGraphics()
    {
        if (const auto flushed = this->FlushComputeCommands(); !flushed)
        {
            return std::unexpected(flushed.error());
        }
        if (!this->has_unjoined_compute)
        {
            return {};
        }
        this->has_unjoined_compute = false;
        // Wait はそのあとに投入した仕事だけを止める。記録済みのグラフィックスを先に出し、コンピュートと重ねる。
        if (const auto flushed = this->FlushGraphicsCommands(); !flushed)
        {
            return std::unexpected(flushed.error());
        }
        this->pending.push_back({PendingKind::GraphicsWaitsCompute, nullptr});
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

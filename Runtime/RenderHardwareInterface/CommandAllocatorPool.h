#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/QueueKind.h"

struct ID3D12Device;
struct ID3D12CommandAllocator;

namespace SDEngine::RenderHardwareInterface
{
    // コマンドアロケータは、GPU が記録したコマンドを実行し終えるまで Reset できない。
    // 返してもらうときにフェンスの値を預かり、その値を GPU が過ぎたものだけを使い回す。
    // Release は、フェンスの値が小さい順（キューに出した順）に呼ぶ。
    class CommandAllocatorPool
    {
      public:
        // reserve_count は、同時に使うアロケータの数。定常状態でヒープを確保しないよう、先に場所を取る。
        [[nodiscard]] static Result<std::unique_ptr<CommandAllocatorPool>> Create(ID3D12Device& device,
                                                                                  uint32_t reserve_count,
                                                                                  QueueKind kind = QueueKind::Direct);

        ~CommandAllocatorPool();
        CommandAllocatorPool(const CommandAllocatorPool&) = delete;
        CommandAllocatorPool& operator=(const CommandAllocatorPool&) = delete;

        // Reset 済みのアロケータを返す。使い回せるものが無ければ新しく作る（定常状態では作らない）。
        [[nodiscard]] Result<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>> Acquire(uint64_t completed_fence_value);

        // fence_value は、このアロケータのコマンドを実行したあとに出した信号の値。
        void Release(Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator, uint64_t fence_value);

      private:
        CommandAllocatorPool() = default;

        struct Entry
        {
            Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
            uint64_t fence_value = 0;
        };

        Microsoft::WRL::ComPtr<ID3D12Device> device;
        QueueKind kind = QueueKind::Direct;
        std::vector<Entry> pending;
    };
}

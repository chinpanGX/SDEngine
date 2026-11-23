#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <wrl/client.h>

#include "Core/Result.h"

struct ID3D12CommandAllocator;

namespace SDEngine::RenderHardwareInterface
{
    class CommandAllocatorPool;
    class CommandList;
    class Device;
    class UploadRingBuffer;

    // フレーム・イン・フライト（D-ENG-09）。BeginFrame と EndFrame の組で 1 フレームを記録して実行する。
    // 記録はシングルスレッド。Device より先に壊す。
    // 壊すとき、最後に出した信号まで GPU を待ってから、アロケータとリングを壊す（待ちの失敗はログに書いて続ける）。
    // 記録の途中（BeginFrame のあとで EndFrame がない）で壊すと、コマンドリストは閉じるだけで実行しない。
    class FrameResources
    {
      public:
        static constexpr uint32_t DEFAULT_FRAME_COUNT = 2;
        static constexpr uint32_t MIN_FRAME_COUNT = 2;
        static constexpr uint32_t MAX_FRAME_COUNT = 3;

        // frame_count が 2 か 3 の外なら Check で止める。
        [[nodiscard]] static Result<std::unique_ptr<FrameResources>> Create(Device& device,
                                                                            uint32_t frame_count = DEFAULT_FRAME_COUNT);

        ~FrameResources();
        FrameResources(const FrameResources&) = delete;
        FrameResources& operator=(const FrameResources&) = delete;

        // 使い回すフレームの GPU の完了を待ち、そのフレームのアロケータとリングの範囲を返してもらい、記録を始める。
        [[nodiscard]] Result<void> BeginFrame();
        // 記録を閉じてキューで実行し、フレームの信号を出す。Present など、実行のあとの処理はこのあとで呼ぶ。
        [[nodiscard]] Result<void> EndFrame();
        // 出したコマンドを GPU がすべて終えるまで待つ。
        [[nodiscard]] Result<void> WaitIdle();

        // BeginFrame から EndFrame までのあいだだけ記録できる。
        [[nodiscard]] CommandList& GetCommandList() noexcept;
        [[nodiscard]] UploadRingBuffer& GetUploadRing() noexcept;
        [[nodiscard]] uint32_t GetFrameCount() const noexcept;
        // 今のフレームの EndFrame が出す信号の値。このフレームのコマンドが使うものを、この値の完了まで残すために使う。
        // BeginFrame から EndFrame までのあいだに、ほかの信号（WaitIdle など）を出すと、この値はずれる。
        [[nodiscard]] uint64_t GetFrameFenceValue() const noexcept;
        // GPU が過ぎた信号の値。
        [[nodiscard]] uint64_t GetCompletedFenceValue() const;

      private:
        explicit FrameResources(Device& owner);

        Device& device;
        std::unique_ptr<CommandList> commands;
        std::unique_ptr<CommandAllocatorPool> allocator_pool;
        std::unique_ptr<UploadRingBuffer> upload_ring;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> current_allocator;
        // フレームごとの、最後に出した信号の値。0 はまだ使っていない。
        std::vector<uint64_t> frame_fence_values;
        uint32_t frame_index = 0;
        bool is_recording = false;
    };
}

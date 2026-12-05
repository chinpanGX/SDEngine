#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/Fence.h"

struct ID3D12CommandAllocator;
struct ID3D12CommandList;

namespace SDEngine::RenderHardwareInterface
{
    class CommandAllocatorPool;
    class CommandList;
    class Device;
    class UploadRingBuffer;

    // フレーム・イン・フライト。BeginFrame と EndFrame の組で 1 フレームを記録して実行する。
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
        // フレームの途中の区切り（下の 2 つの Submit）も、ここで順にまとめて投入する。途中で投入すると、残りを CPU
        // が記録するあいだ GPU が空き、フレーム時間に CPU の記録の時間が入るため。
        [[nodiscard]] Result<void> EndFrame();
        // Async Compute（キューの間の待ち合わせ）。BeginFrame から EndFrame までのあいだだけ呼ぶ。
        // コンピュートのキューで記録するリスト。最初に呼んだときに記録を始める。
        [[nodiscard]] Result<CommandList*> GetComputeCommandList();
        // ここまでのグラフィックスの記録を直接キューで実行し、コンピュートのキューにその完了を待たせる。待たせる前に、
        // ここまでのコンピュートの記録もコンピュートのキューで実行する。実際の投入は EndFrame で、この順に行う。
        // グラフィックスの記録は同じアロケータで続ける（記録の状態は引き継がない）。
        [[nodiscard]] Result<void> SubmitGraphicsForCompute();
        // ここまでのコンピュートの記録をコンピュートのキューで実行し、直接キューにその完了を待たせる。待たせる前に、
        // ここまでのグラフィックスの記録も直接キューで実行する。待たせるコンピュートの仕事が無ければ何もしない。EndFrame
        // も、残ったコンピュートの記録をこれで合流させる。
        [[nodiscard]] Result<void> SubmitComputeForGraphics();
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
        // 記録済みのコンピュートのリストを閉じて、コンピュートのキューへの投入を予約する（待ち合わせの信号は出さない）。
        [[nodiscard]] Result<void> FlushComputeCommands();
        // 記録済みのグラフィックスのリストを閉じて、直接キューへの投入を予約し、同じアロケータで記録を続ける。
        [[nodiscard]] Result<void> FlushGraphicsCommands();
        // 予約した投入と待ち合わせを、予約した順にキューへ出す。
        [[nodiscard]] Result<void> SubmitPending();

        // EndFrame でまとめて出す、フレームの途中の区切り。
        enum class PendingKind : uint8_t
        {
            ExecuteGraphics,
            ExecuteCompute,
            // 直接キューが信号を出し、コンピュートのキューが待つ。
            ComputeWaitsGraphics,
            // コンピュートのキューが信号を出し、直接キューが待つ。
            GraphicsWaitsCompute,
        };
        struct PendingSubmit
        {
            PendingKind kind = PendingKind::ExecuteGraphics;
            ID3D12CommandList* list = nullptr;
        };
        // 前のフレームの容量を使い回す（毎フレームの確保をしない）。
        std::vector<PendingSubmit> pending;

        Device& device;
        std::unique_ptr<CommandList> commands;
        std::unique_ptr<CommandAllocatorPool> allocator_pool;
        std::unique_ptr<UploadRingBuffer> upload_ring;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> current_allocator;
        // Async Compute。コンピュートのアロケータも、フレームの信号（直接キュー）の値で返す。直接キューはフレームの
        // 信号の前にコンピュートを待つので、その値の完了はコンピュートの完了も含む。
        std::unique_ptr<CommandList> compute_commands;
        std::unique_ptr<CommandAllocatorPool> compute_allocator_pool;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> current_compute_allocator;
        // キューの間の待ち合わせの信号。Device のフェンス（フレームの信号）は途中で出さない（GetFrameFenceValue
        // がずれる）。
        std::unique_ptr<Fence> graphics_to_compute;
        std::unique_ptr<Fence> compute_to_graphics;
        bool is_compute_recording = false;
        bool has_compute_commands = false;
        // コンピュートのキューへの投入を予約したが、まだ直接キューに待たせていない仕事があるか。
        bool has_unjoined_compute = false;
        // フレームごとの、最後に出した信号の値。0 はまだ使っていない。
        std::vector<uint64_t> frame_fence_values;
        uint32_t frame_index = 0;
        bool is_recording = false;
    };
}

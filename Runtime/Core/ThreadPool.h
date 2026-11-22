#pragma once

#include <condition_variable>
#include <coroutine>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "Core/Task.h"

namespace SDEngine
{
    namespace Detail
    {
        // ワーカーの数: コア数から 3（メイン、ネットワーク、ウィンドウ）を引いた数で、最低 1（D-ENG-55）。
        // 符号なしの引き算が桁あふれしないよう、引く前に比べる。
        [[nodiscard]] uint32_t CalculateWorkerCount(uint32_t core_count);

        // コア数は論理プロセッサの数（D-ENG-55）。取れなければ 1。
        [[nodiscard]] uint32_t GetCoreCount();
    }

    // 再開するコルーチンのハンドルの列を、全ワーカーで共有する 1 本で持つスレッドプール（D-ENG-27）。
    // ワーカーでは RenderHardwareInterface と ECS に触らない（D-ENG-09）。
    class ThreadPool
    {
      public:
        explicit ThreadPool(uint32_t worker_count);
        ThreadPool(const ThreadPool&) = delete;
        ThreadPool& operator=(const ThreadPool&) = delete;

        ~ThreadPool();

        // 持ち主はこの列になる。破棄までに再開されなかったハンドルは destroy する。
        void Enqueue(Detail::QueuedContinuation continuation);

        // ワーカーに停止を伝えて終わるまで待ち、列に残ったハンドルを再開せずに破棄する（待たれている Task なら、待っている側も。D-ENG-64）。2 回呼んでもよい。
        void Stop();

        [[nodiscard]] uint32_t GetWorkerCount() const noexcept;

        [[nodiscard]] bool IsWorkerThread(std::thread::id thread_id) const;

      private:
        std::mutex mutex;
        std::condition_variable_any condition;
        std::deque<Detail::QueuedContinuation> queue;
        std::vector<std::thread::id> worker_ids;
        // 最後に宣言する。壊れるときに最初に止め、列と mutex より先に消えないようにする。
        std::vector<std::jthread> workers;
    };
}

#pragma once

#include <coroutine>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

#include "Core/ThreadPool.h"

namespace SDEngine
{
    // スレッドプールと、メインスレッドで再開する続きの列を持つ RAII のオブジェクト（D-ENG-55）。
    // 作ったスレッドがメインスレッドになり、作ると「今のスケジューラ」になる。Async の関数はそれを使う。
    // 同時に 2 つは作れない（Check で止める）。破棄でワーカーを止めて待ち、列に残った続きは再開せずに破棄する。
    // その続きを co_await で待っているコルーチンのフレームも、つながりをたどって再開せずに破棄する（D-ENG-64）。
    // ただし実行中の Task<T> で持ち主がまだ生きているときは破棄せず、OperationCanceledException を入れて終わった状態にし、
    // 後始末は持ち主に任せる（D-ENG-65）。
    // FR-TASK-03 で、段階ごとの列に広げる。
    class TaskScheduler
    {
      public:
        TaskScheduler();
        TaskScheduler(const TaskScheduler&) = delete;
        TaskScheduler& operator=(const TaskScheduler&) = delete;

        ~TaskScheduler();

        // 今のスケジューラ。無いときはプログラムのバグなので Check で止める。
        [[nodiscard]] static TaskScheduler& GetCurrent();

        // メインスレッドで呼ぶ。SwitchToMainThread() で積まれた続きを、積まれた順に再開する。
        // 毎フレーム回すので、2 本の列を入れ替えて使い回し、定常状態で確保しない（D-ENG-37）。
        void RunMainThreadQueue();

        void EnqueueToThreadPool(Detail::QueuedContinuation continuation);
        void EnqueueToMainThread(Detail::QueuedContinuation continuation);

        [[nodiscard]] bool IsMainThread() const noexcept;
        [[nodiscard]] uint32_t GetWorkerCount() const noexcept;
        [[nodiscard]] bool IsWorkerThread(std::thread::id thread_id) const;

      private:
        std::thread::id main_thread_id;
        ThreadPool thread_pool;
        std::mutex main_queue_mutex;
        std::vector<Detail::QueuedContinuation> pending_main_queue;
        std::vector<Detail::QueuedContinuation> running_main_queue;
    };
}

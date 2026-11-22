#include "pch.h"
#include "Core/TaskScheduler.h"

#include "Core/Assert.h"

namespace SDEngine
{
    namespace
    {
        std::atomic<TaskScheduler*> current_scheduler = nullptr;

        // 続きの持ち主は列だけなので、再開しないで捨てるときは destroy する。
        // 待たれている Task なら、待っている側のフレームも破棄する（D-ENG-64）。
        // 実行中で持ち主が生きている Task は、キャンセルで終えて持ち主に任せる（D-ENG-65）。
        void DestroyAll(std::vector<Detail::QueuedContinuation>& continuations)
        {
            for (const Detail::QueuedContinuation& continuation : continuations)
            {
                continuation.Destroy();
            }
            continuations.clear();
        }
    }

    TaskScheduler::TaskScheduler()
        : main_thread_id(std::this_thread::get_id()), thread_pool(Detail::CalculateWorkerCount(Detail::GetCoreCount()))
    {
        constexpr uint32_t MAIN_QUEUE_CAPACITY = 256;
        this->pending_main_queue.reserve(MAIN_QUEUE_CAPACITY);
        this->running_main_queue.reserve(MAIN_QUEUE_CAPACITY);

        TaskScheduler* expected = nullptr;
        Check(current_scheduler.compare_exchange_strong(expected, this), "TaskScheduler を同時に 2 つ作った");
    }

    TaskScheduler::~TaskScheduler()
    {
        // ワーカーが再開した続きが GetCurrent() を呼べるよう、ワーカーが止まってから外す。
        this->thread_pool.Stop();
        current_scheduler.store(nullptr);

        DestroyAll(this->pending_main_queue);
        DestroyAll(this->running_main_queue);
    }

    TaskScheduler& TaskScheduler::GetCurrent()
    {
        TaskScheduler* scheduler = current_scheduler.load();
        Check(scheduler != nullptr, "TaskScheduler を作る前に、スレッドの切り替えを使った");
        return *scheduler;
    }

    void TaskScheduler::RunMainThreadQueue()
    {
        Check(this->IsMainThread(), "RunMainThreadQueue をメインスレッド以外で呼んだ");
        {
            std::lock_guard lock(this->main_queue_mutex);
            this->pending_main_queue.swap(this->running_main_queue);
        }
        // 再開した続きが、また SwitchToMainThread() で積んでもよい（次の回で再開する）。
        for (const Detail::QueuedContinuation& continuation : this->running_main_queue)
        {
            continuation.handle.resume();
        }
        this->running_main_queue.clear();
    }

    void TaskScheduler::EnqueueToThreadPool(Detail::QueuedContinuation continuation)
    {
        this->thread_pool.Enqueue(continuation);
    }

    void TaskScheduler::EnqueueToMainThread(Detail::QueuedContinuation continuation)
    {
        std::lock_guard lock(this->main_queue_mutex);
        this->pending_main_queue.push_back(continuation);
    }

    bool TaskScheduler::IsMainThread() const noexcept
    {
        return std::this_thread::get_id() == this->main_thread_id;
    }

    uint32_t TaskScheduler::GetWorkerCount() const noexcept
    {
        return this->thread_pool.GetWorkerCount();
    }

    bool TaskScheduler::IsWorkerThread(std::thread::id thread_id) const
    {
        return this->thread_pool.IsWorkerThread(thread_id);
    }
}

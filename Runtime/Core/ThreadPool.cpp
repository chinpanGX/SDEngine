#include "pch.h"
#include "Core/ThreadPool.h"

#include "Core/Assert.h"
#include "Core/Thread.h"

namespace SDEngine
{
    namespace Detail
    {
        uint32_t CalculateWorkerCount(uint32_t core_count)
        {
            constexpr uint32_t RESERVED_THREAD_COUNT = 3;
            if (core_count <= RESERVED_THREAD_COUNT)
            {
                return 1;
            }
            return core_count - RESERVED_THREAD_COUNT;
        }

        uint32_t GetCoreCount()
        {
            return std::max(1u, static_cast<uint32_t>(std::thread::hardware_concurrency()));
        }
    }

    ThreadPool::ThreadPool(uint32_t worker_count)
    {
        this->workers.reserve(worker_count);
        this->worker_ids.reserve(worker_count);
        // worker_ids は作るあいだだけ書き換える。IsWorkerThread がロックなしで読めるよう、作り終えたあとは変えない。
        for (uint32_t index = 0; index < worker_count; ++index)
        {
            this->workers.push_back(StartThread("Worker " + std::to_string(index), [this](std::stop_token stop_token) {
                while (true)
                {
                    Detail::QueuedContinuation continuation;
                    {
                        std::unique_lock lock(this->mutex);
                        if (!this->condition.wait(lock, stop_token, [this] { return !this->queue.empty(); }) ||
                            stop_token.stop_requested())
                        {
                            return;
                        }
                        continuation = this->queue.front();
                        this->queue.pop_front();
                    }
                    continuation.handle.resume();
                }
            }));
            this->worker_ids.push_back(this->workers.back().get_id());
        }
    }

    ThreadPool::~ThreadPool()
    {
        this->Stop();
    }

    void ThreadPool::Enqueue(Detail::QueuedContinuation continuation)
    {
        {
            std::lock_guard lock(this->mutex);
            this->queue.push_back(continuation);
        }
        this->condition.notify_one();
    }

    void ThreadPool::Stop()
    {
        for (std::jthread& worker : this->workers)
        {
            worker.request_stop();
        }
        for (std::jthread& worker : this->workers)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }

        // ワーカーはもういないので、ロックなしで触れる。
        for (const Detail::QueuedContinuation& continuation : this->queue)
        {
            continuation.Destroy(Detail::ContinuationDestructionReason::SchedulerStopped);
        }
        this->queue.clear();
    }

    uint32_t ThreadPool::GetWorkerCount() const noexcept
    {
        return static_cast<uint32_t>(this->workers.size());
    }

    bool ThreadPool::IsWorkerThread(std::thread::id thread_id) const
    {
        return std::ranges::find(this->worker_ids, thread_id) != this->worker_ids.end();
    }
}

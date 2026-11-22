#include "pch.h"
#include "Core/SyncWait.h"

#include <thread>

#include "Core/Assert.h"
#include "Core/TaskScheduler.h"

namespace SDEngine::Detail
{
    TaskScheduler& GetSyncWaitScheduler()
    {
        TaskScheduler& scheduler = TaskScheduler::GetCurrent();
        Check(!scheduler.IsWorkerThread(std::this_thread::get_id()), "SyncWait をスレッドプールのワーカーから呼んだ");
        return scheduler;
    }

    void SyncWaitSignal::Set()
    {
        // 待つ側が印を見て先に終わり、この印が消えたあとで通知しないよう、ロックの中で通知する。
        std::lock_guard lock(this->mutex);
        this->done = true;
        this->condition.notify_all();
    }

    void SyncWaitSignal::Wait(TaskScheduler& scheduler)
    {
        if (!scheduler.IsMainThread())
        {
            std::unique_lock lock(this->mutex);
            this->condition.wait(lock, [this] { return this->done; });
            return;
        }

        Check(!scheduler.IsRunningContinuations(),
              "SyncWait を、段階（RunTiming）か切り替えの列（RunMainThreadQueue）の中から呼んだ");
        // 切り替えの列に積まれても、こちらは通知されないので、短い間隔で見に行く。
        constexpr std::chrono::milliseconds POLL_INTERVAL(1);
        while (true)
        {
            {
                std::lock_guard lock(this->mutex);
                if (this->done)
                {
                    return;
                }
            }
            scheduler.RunMainThreadQueue();
            std::unique_lock lock(this->mutex);
            if (this->condition.wait_for(lock, POLL_INTERVAL, [this] { return this->done; }))
            {
                return;
            }
        }
    }
}

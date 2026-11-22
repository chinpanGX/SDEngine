#include "pch.h"
#include "Core/Async.h"

#include "Core/TaskScheduler.h"

namespace SDEngine::Async
{
    bool SwitchToMainThreadAwaiter::await_ready() const
    {
        return TaskScheduler::GetCurrent().IsMainThread();
    }

    SwitchToThreadPoolAwaiter SwitchToThreadPool() noexcept
    {
        return {};
    }

    SwitchToMainThreadAwaiter SwitchToMainThread() noexcept
    {
        return {};
    }
}

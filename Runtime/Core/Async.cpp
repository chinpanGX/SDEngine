#include "pch.h"
#include "Core/Async.h"

#include "Core/Assert.h"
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

    SwitchToMainThreadAwaiter SwitchToMainThread(FrameTiming timing) noexcept
    {
        return SwitchToMainThreadAwaiter(timing);
    }

    FrameAwaiter WaitForTiming(FrameTiming timing) noexcept
    {
        return FrameAwaiter(timing, 0);
    }

    FrameAwaiter NextFrame(FrameTiming timing) noexcept
    {
        return FrameAwaiter(timing, 1);
    }

    FrameAwaiter DelayFrame(uint32_t frame_count, FrameTiming timing)
    {
        Check(frame_count >= 1, "DelayFrame に 0 フレームを渡した（同じフレームで待つのは WaitForTiming）");
        return FrameAwaiter(timing, frame_count);
    }

    DelayAwaiter Delay(std::chrono::nanoseconds duration, FrameTiming timing) noexcept
    {
        return DelayAwaiter(timing, duration);
    }
}

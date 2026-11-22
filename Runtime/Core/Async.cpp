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

    SwitchToThreadPoolAwaiter SwitchToThreadPool(std::stop_token stop_token) noexcept
    {
        return SwitchToThreadPoolAwaiter(std::move(stop_token));
    }

    SwitchToMainThreadAwaiter SwitchToMainThread(FrameTiming timing, std::stop_token stop_token) noexcept
    {
        return SwitchToMainThreadAwaiter(timing, std::move(stop_token));
    }

    FrameAwaiter WaitForTiming(FrameTiming timing, std::stop_token stop_token) noexcept
    {
        return FrameAwaiter(timing, 0, std::move(stop_token));
    }

    FrameAwaiter NextFrame(FrameTiming timing, std::stop_token stop_token) noexcept
    {
        return FrameAwaiter(timing, 1, std::move(stop_token));
    }

    FrameAwaiter DelayFrame(uint32_t frame_count, FrameTiming timing, std::stop_token stop_token)
    {
        Check(frame_count >= 1, "DelayFrame に 0 フレームを渡した（同じフレームで待つのは WaitForTiming）");
        return FrameAwaiter(timing, frame_count, std::move(stop_token));
    }

    DelayAwaiter Delay(std::chrono::nanoseconds duration, FrameTiming timing, std::stop_token stop_token) noexcept
    {
        return DelayAwaiter(timing, duration, std::move(stop_token));
    }
}

#pragma once

#include <chrono>
#include <concepts>
#include <coroutine>
#include <cstdint>
#include <type_traits>
#include <utility>

#include "Core/FrameTiming.h"
#include "Core/Task.h"
#include "Core/TaskScheduler.h"

namespace SDEngine::Async
{
    // どの切り替えも、今の TaskScheduler を使う。co_await のあとは元のスレッドに戻らない。
    class SwitchToThreadPoolAwaiter
    {
      public:
        // ワーカーで呼んでも常に列に積む（D-ENG-55）。
        bool await_ready() const noexcept
        {
            return false;
        }

        template <typename Promise> void await_suspend(std::coroutine_handle<Promise> continuation) const
        {
            TaskScheduler::GetCurrent().EnqueueToThreadPool(Detail::QueuedContinuation::Make(continuation));
        }

        void await_resume() const noexcept
        {
        }
    };

    class SwitchToMainThreadAwaiter
    {
      public:
        explicit SwitchToMainThreadAwaiter(FrameTiming timing) noexcept : timing(timing)
        {
        }

        // すでにメインスレッドにいるときは、止まらずにすぐ続ける（D-ENG-55）。
        bool await_ready() const;

        template <typename Promise> void await_suspend(std::coroutine_handle<Promise> continuation) const
        {
            TaskScheduler::GetCurrent().EnqueueToMainThread(Detail::QueuedContinuation::Make(continuation),
                                                            this->timing);
        }

        void await_resume() const noexcept
        {
        }

      private:
        FrameTiming timing;
    };

    // ヒープを確保しない待ち受けの型（D-ENG-37、D-ENG-55）。待つ情報はこの型の中（コルーチンのフレームの中）に置く。
    // 続きは、どのスレッドから待っても、メインスレッドの指定した段階で再開する。
    class TimingAwaiter : protected Detail::TimingWaiter
    {
      public:
        bool await_ready() const noexcept
        {
            return false;
        }

        template <typename Promise> void await_suspend(std::coroutine_handle<Promise> continuation)
        {
            this->continuation = Detail::QueuedContinuation::Make(continuation);
            TaskScheduler::GetCurrent().EnqueueWaiter(*this, this->frame_delay);
        }

        void await_resume() const noexcept
        {
        }

      protected:
        TimingAwaiter(FrameTiming timing, uint32_t frame_delay) noexcept : frame_delay(frame_delay)
        {
            this->timing = timing;
        }

      private:
        uint32_t frame_delay;
    };

    // フレームの数だけ待つ。WaitForTiming、NextFrame、DelayFrame が返す。
    class FrameAwaiter : public TimingAwaiter
    {
      public:
        FrameAwaiter(FrameTiming timing, uint32_t frame_delay) noexcept : TimingAwaiter(timing, frame_delay)
        {
        }
    };

    // 時間だけ待つ。Delay が返す。
    class DelayAwaiter : public TimingAwaiter
    {
      public:
        DelayAwaiter(FrameTiming timing, std::chrono::nanoseconds duration) noexcept
            : TimingAwaiter(timing, 0), duration(duration)
        {
        }

        template <typename Promise> void await_suspend(std::coroutine_handle<Promise> continuation)
        {
            // 待ち始めた時刻から数える。
            this->deadline = Detail::CalculateDeadline(this->duration);
            TimingAwaiter::await_suspend(continuation);
        }

      private:
        std::chrono::nanoseconds duration;
    };

    // 条件が真（WaitWhile は偽）になるまで待つ。WaitUntil、WaitWhile が返す。
    // 条件は、メインスレッドで、段階を回すときに評価する。
    template <typename Predicate>
        requires std::predicate<Predicate&>
    class ConditionAwaiter : public TimingAwaiter
    {
      public:
        ConditionAwaiter(Predicate predicate, bool expected, FrameTiming timing)
            : TimingAwaiter(timing, 0), predicate(std::move(predicate)), expected(expected)
        {
            this->condition = &ConditionAwaiter::Evaluate;
        }

      private:
        static bool Evaluate(Detail::TimingWaiter& waiter)
        {
            // 列につながれた waiter は、必ず ConditionAwaiter の基底。
            ConditionAwaiter& self = static_cast<ConditionAwaiter&>(waiter);
            return static_cast<bool>(self.predicate()) == self.expected;
        }

        Predicate predicate;
        bool expected;
    };

    // ワーカーで呼んでも、メインスレッドの指定した段階で再開する（既定は Simulation。D-ENG-55）。
    [[nodiscard]] SwitchToThreadPoolAwaiter SwitchToThreadPool() noexcept;
    [[nodiscard]] SwitchToMainThreadAwaiter SwitchToMainThread(FrameTiming timing = FrameTiming::Simulation) noexcept;

    // 今のフレームでその段階をまだ回していなければ同じフレームで、回したあとなら次のフレームで再開する（D-ENG-55）。
    // 名前は Yield にしない（Win32 のマクロとぶつかる。D-ENG-39）。
    [[nodiscard]] FrameAwaiter WaitForTiming(FrameTiming timing) noexcept;

    // 必ず次のフレーム以降の、指定した段階で再開する。
    [[nodiscard]] FrameAwaiter NextFrame(FrameTiming timing = FrameTiming::Simulation) noexcept;

    // 呼んだフレームから数えて frame_count 回目の BeginFrame() のあと、指定した段階で再開する。frame_count は 1 以上。
    [[nodiscard]] FrameAwaiter DelayFrame(uint32_t frame_count, FrameTiming timing = FrameTiming::Simulation);

    // 指定した時間（steady_clock の実時間）より前には再開しない。時間の倍率や一時停止は受けない。
    [[nodiscard]] DelayAwaiter Delay(std::chrono::nanoseconds duration,
                                     FrameTiming timing = FrameTiming::Simulation) noexcept;

    template <typename Predicate>
        requires std::predicate<Predicate&>
    [[nodiscard]] ConditionAwaiter<Predicate> WaitUntil(Predicate predicate,
                                                        FrameTiming timing = FrameTiming::Simulation)
    {
        return ConditionAwaiter<Predicate>(std::move(predicate), true, timing);
    }

    template <typename Predicate>
        requires std::predicate<Predicate&>
    [[nodiscard]] ConditionAwaiter<Predicate> WaitWhile(Predicate predicate,
                                                        FrameTiming timing = FrameTiming::Simulation)
    {
        return ConditionAwaiter<Predicate>(std::move(predicate), false, timing);
    }

    // ワーカーへ移ってから function を呼び、戻り値を返す。function はコルーチンのフレームに値で持つ（D-ENG-30）。
    template <typename Function>
        requires std::invocable<Function&> && TaskValue<std::invoke_result_t<Function&>>
    Task<std::invoke_result_t<Function&>> RunOnThreadPool(Function function)
    {
        co_await SwitchToThreadPool();
        if constexpr (std::is_void_v<std::invoke_result_t<Function&>>)
        {
            function();
        }
        else
        {
            co_return function();
        }
    }
}

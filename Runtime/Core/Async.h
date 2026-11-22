#pragma once

#include <concepts>
#include <coroutine>
#include <type_traits>
#include <utility>

#include "Core/Task.h"
#include "Core/TaskScheduler.h"

namespace SDEngine::Async
{
    // どちらの切り替えも、今の TaskScheduler を使う。co_await のあとは元のスレッドに戻らない。
    class SwitchToThreadPoolAwaiter
    {
      public:
        // ワーカーで呼んでも常に列に積む（D-ENG-55）。
        bool await_ready() const noexcept
        {
            return false;
        }

        template <typename Promise>
        void await_suspend(std::coroutine_handle<Promise> continuation) const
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
        // すでにメインスレッドにいるときは、止まらずにすぐ続ける（D-ENG-55）。
        bool await_ready() const;

        template <typename Promise>
        void await_suspend(std::coroutine_handle<Promise> continuation) const
        {
            TaskScheduler::GetCurrent().EnqueueToMainThread(Detail::QueuedContinuation::Make(continuation));
        }

        void await_resume() const noexcept
        {
        }
    };

    // ワーカーから戻るときに再開する段階は FR-TASK-03 で足す（既定は Simulation）。
    [[nodiscard]] SwitchToThreadPoolAwaiter SwitchToThreadPool() noexcept;
    [[nodiscard]] SwitchToMainThreadAwaiter SwitchToMainThread() noexcept;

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

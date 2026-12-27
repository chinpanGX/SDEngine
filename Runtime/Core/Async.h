#pragma once

#include <atomic>
#include <chrono>
#include <concepts>
#include <coroutine>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <ranges>
#include <stop_token>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "Core/Assert.h"
#include "Core/FrameTiming.h"
#include "Core/OperationCanceledException.h"
#include "Core/Task.h"
#include "Core/TaskCompletionSource.h"
#include "Core/TaskScheduler.h"
#include "Core/TaskVoid.h"
#include "Core/UnobservedExceptionHandler.h"

namespace SDEngine::Async
{
    // WhenAny の戻り値。勝ったタスクの添字と値。
    template <typename T>
        requires(TaskValue<T> && !std::is_void_v<T>)
    struct WhenAnyResult
    {
        uint32_t index;
        T value;
    };
}

namespace SDEngine::Detail
{
    // 止められていたら OperationCanceledException を投げる。待つ関数の await_resume が呼ぶ。
    inline void ThrowIfStopRequested(const std::stop_token& stop_token)
    {
        if (stop_token.stop_requested())
        {
            throw OperationCanceledException();
        }
    }

    template <typename T> struct WhenAllReturn
    {
        using Type = std::vector<T>;
    };

    template <> struct WhenAllReturn<void>
    {
        using Type = void;
    };

    // Task<> の並びは、添字だけを返す。
    template <typename T> struct WhenAnyReturn
    {
        using Type = Async::WhenAnyResult<T>;
    };

    template <> struct WhenAnyReturn<void>
    {
        using Type = uint32_t;
    };

    template <typename T> using WhenSlotValue = std::conditional_t<std::is_void_v<T>, NoValue, T>;

    // WhenAll と WhenAny が、並びの 1 つのタスクを待つコルーチン。結果か例外を state に渡す。
    // slot は、vector なら添字（uint32_t）、tuple なら添字の std::integral_constant。
    // WhenAll と WhenAny の呼び出しより長く生きることがあるので、state は共有で持つ。
    template <typename T, typename State, typename Slot>
        requires TaskValue<T> &&
                 requires(State& state, Slot slot, WhenSlotValue<T>&& value, const std::exception_ptr& error) {
                     state.Abandon();
                     state.SetResult(slot, std::move(value));
                     state.SetException(error);
                 }
    TaskVoid WatchTask(Task<T> task, std::shared_ptr<State> state, Slot slot)
    {
        // TaskVoid の破棄で続きの連鎖が途切れないよう、待ち合わせの完了元にも伝える。
        struct AbandonOnDestroy
        {
            State* pending;

            ~AbandonOnDestroy()
            {
                if (this->pending != nullptr)
                {
                    this->pending->Abandon();
                }
            }
        } abandon{state.get()};

        std::optional<WhenSlotValue<T>> value;
        std::exception_ptr error;
        try
        {
            if constexpr (std::is_void_v<T>)
            {
                co_await std::move(task);
                value.emplace();
            }
            else
            {
                T result = co_await std::move(task);
                value.emplace(std::move(result));
            }
            state->SetResult(slot, std::move(*value));
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            error = std::current_exception();
        }

        abandon.pending = nullptr;
        if (error != nullptr)
        {
            state->SetException(error);
        }
    }

    // WhenAll（同じ型の並び）の状態。最後のタスクが終わった側が、結果をまとめて完了させる。
    template <typename T>
        requires TaskValue<T>
    class WhenAllVectorState
    {
      public:
        explicit WhenAllVectorState(uint32_t count) : slots(count), remaining(count)
        {
        }

        Task<typename WhenAllReturn<T>::Type> GetTask()
        {
            return this->source.GetTask();
        }

        void Abandon() noexcept
        {
            CompletionSourceAccess::Abandon(this->source);
        }

        void SetResult(uint32_t index, WhenSlotValue<T>&& value)
        {
            // 別々の要素への書き込みなので競合しない。最後に数えた側が、全部の書き込みを見る。
            this->slots[index].emplace(std::move(value));
            if (this->remaining.fetch_sub(1, std::memory_order_acq_rel) != 1)
            {
                return;
            }
            if constexpr (std::is_void_v<T>)
            {
                this->source.TrySetResult();
            }
            else
            {
                std::vector<T> results;
                results.reserve(this->slots.size());
                for (std::optional<T>& slot : this->slots)
                {
                    results.push_back(std::move(*slot));
                }
                this->source.TrySetResult(std::move(results));
            }
        }

        // 最初の例外だけを届け、あとから出た例外は誰も受け取らなかった例外の処理に渡す。
        void SetException(const std::exception_ptr& exception)
        {
            if (!this->source.TrySetException(exception))
            {
                ReportUnobservedException(exception);
            }
        }

      private:
        TaskCompletionSource<typename WhenAllReturn<T>::Type> source;
        std::vector<std::optional<WhenSlotValue<T>>> slots;
        std::atomic<uint32_t> remaining;
    };

    // WhenAll（型の違う並び）の状態。
    template <typename... Ts>
        requires(sizeof...(Ts) >= 1 && ((TaskValue<Ts> && !std::is_void_v<Ts>) && ...))
    class WhenAllTupleState
    {
      public:
        WhenAllTupleState() : remaining(sizeof...(Ts))
        {
        }

        Task<std::tuple<Ts...>> GetTask()
        {
            return this->source.GetTask();
        }

        void Abandon() noexcept
        {
            CompletionSourceAccess::Abandon(this->source);
        }

        template <uint32_t Index, typename Value> void SetResult(std::integral_constant<uint32_t, Index>, Value&& value)
        {
            std::get<Index>(this->slots).emplace(std::move(value));
            if (this->remaining.fetch_sub(1, std::memory_order_acq_rel) != 1)
            {
                return;
            }
            this->Complete(std::index_sequence_for<Ts...>());
        }

        void SetException(const std::exception_ptr& exception)
        {
            if (!this->source.TrySetException(exception))
            {
                ReportUnobservedException(exception);
            }
        }

      private:
        template <std::size_t... Indexes> void Complete(std::index_sequence<Indexes...>)
        {
            this->source.TrySetResult(std::tuple<Ts...>(std::move(*std::get<Indexes>(this->slots))...));
        }

        TaskCompletionSource<std::tuple<Ts...>> source;
        std::tuple<std::optional<Ts>...> slots;
        std::atomic<uint32_t> remaining;
    };

    template <typename State, typename... Ts, std::size_t... Indexes>
    void StartWhenAllTuple(const std::shared_ptr<State>& state, std::index_sequence<Indexes...>, Task<Ts>&... tasks)
    {
        (WatchTask(std::move(tasks), state, std::integral_constant<uint32_t, Indexes>()).Forget(), ...);
    }

    // WhenAny の状態。最初に終わったものだけが完了させる。
    template <typename T>
        requires TaskValue<T>
    class WhenAnyState
    {
      public:
        explicit WhenAnyState(uint32_t count) : inputs_not_abandoned(count)
        {
        }

        Task<typename WhenAnyReturn<T>::Type> GetTask()
        {
            return this->source.GetTask();
        }

        void Abandon() noexcept
        {
            // 個別の完了元が消えても、まだ勝てる入力がある。終了時は再開せずに連鎖をたどって破棄する。
            if (CurrentContinuationDestructionReason() == ContinuationDestructionReason::SchedulerStopped ||
                this->inputs_not_abandoned.fetch_sub(1, std::memory_order_relaxed) == 1)
            {
                CompletionSourceAccess::Abandon(this->source);
            }
        }

        void SetResult(uint32_t index, WhenSlotValue<T>&& value)
        {
            if constexpr (std::is_void_v<T>)
            {
                this->source.TrySetResult(index);
            }
            else
            {
                this->source.TrySetResult(Async::WhenAnyResult<T>{index, std::move(value)});
            }
        }

        // 負けたタスクの例外は、キャンセルを除いて、誰も受け取らなかった例外の処理に渡す。
        void SetException(const std::exception_ptr& exception)
        {
            if (!this->source.TrySetException(exception))
            {
                ReportUnobservedException(exception);
            }
        }

      private:
        TaskCompletionSource<typename WhenAnyReturn<T>::Type> source;
        std::atomic<uint32_t> inputs_not_abandoned;
    };
}

namespace SDEngine::Async
{
    // どの切り替えも、今の TaskScheduler を使う。co_await のあとは元のスレッドに戻らない。
    class SwitchToThreadPoolAwaiter
    {
      public:
        explicit SwitchToThreadPoolAwaiter(std::stop_token stop_token) noexcept : stop_token(std::move(stop_token))
        {
        }

        // ワーカーで呼んでも常に列に積む。
        bool await_ready() const noexcept
        {
            return false;
        }

        template <typename Promise> void await_suspend(std::coroutine_handle<Promise> continuation) const
        {
            TaskScheduler::GetCurrent().EnqueueToThreadPool(Detail::QueuedContinuation::Make(continuation));
        }

        // ワーカーで再開したときに止められていれば投げる。
        void await_resume() const
        {
            Detail::ThrowIfStopRequested(this->stop_token);
        }

      private:
        std::stop_token stop_token;
    };

    class SwitchToMainThreadAwaiter
    {
      public:
        SwitchToMainThreadAwaiter(FrameTiming timing, std::stop_token stop_token) noexcept
            : timing(timing), stop_token(std::move(stop_token))
        {
        }

        // すでにメインスレッドにいるときは、止まらずにすぐ続ける。
        bool await_ready() const;

        template <typename Promise> void await_suspend(std::coroutine_handle<Promise> continuation) const
        {
            TaskScheduler::GetCurrent().EnqueueToMainThread(Detail::QueuedContinuation::Make(continuation),
                                                            this->timing);
        }

        void await_resume() const
        {
            Detail::ThrowIfStopRequested(this->stop_token);
        }

      private:
        FrameTiming timing;
        std::stop_token stop_token;
    };

    // ヒープを確保しない待ち受けの型。待つ情報はこの型の中（コルーチンのフレームの中）に置く。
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

        // 止められたことは、メインスレッドが段階を回すときに気づいて再開するので、ここで投げる。
        void await_resume() const
        {
            Detail::ThrowIfStopRequested(this->stop_token);
        }

      protected:
        TimingAwaiter(FrameTiming timing, uint32_t frame_delay, std::stop_token stop_token) noexcept
            : frame_delay(frame_delay)
        {
            this->timing = timing;
            this->stop_token = std::move(stop_token);
        }

      private:
        uint32_t frame_delay;
    };

    // フレームの数だけ待つ。WaitForTiming、NextFrame、DelayFrame が返す。
    class FrameAwaiter : public TimingAwaiter
    {
      public:
        FrameAwaiter(FrameTiming timing, uint32_t frame_delay, std::stop_token stop_token) noexcept
            : TimingAwaiter(timing, frame_delay, std::move(stop_token))
        {
        }
    };

    // 時間だけ待つ。Delay が返す。
    class DelayAwaiter : public TimingAwaiter
    {
      public:
        DelayAwaiter(FrameTiming timing, std::chrono::nanoseconds duration, std::stop_token stop_token) noexcept
            : TimingAwaiter(timing, 0, std::move(stop_token)), duration(duration)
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
        ConditionAwaiter(Predicate predicate, bool expected, FrameTiming timing, std::stop_token stop_token)
            : TimingAwaiter(timing, 0, std::move(stop_token)), predicate(std::move(predicate)), expected(expected)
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

    // ワーカーで呼んでも、メインスレッドの指定した段階で再開する（既定は Simulation）。
    [[nodiscard]] SwitchToThreadPoolAwaiter SwitchToThreadPool(std::stop_token stop_token = {}) noexcept;
    [[nodiscard]] SwitchToMainThreadAwaiter SwitchToMainThread(FrameTiming timing = FrameTiming::Simulation,
                                                               std::stop_token stop_token = {}) noexcept;

    // 次にその段階を回すときに再開する。FixedUpdate では、同じフレームの次の刻みでも再開する。
    // FixedUpdate は、停止中、一時停止中、Time Scale 0 の間は回らない。その間は、stop_token で止めても再開しない。
    // 再生を止めても待ちは残り、次の再生の最初の刻みで再開する。待つ側は、再開したあとにシーンの中身が変わっているとみなす。
    // 名前は Yield にしない（Win32 のマクロとぶつかる）。
    [[nodiscard]] FrameAwaiter WaitForTiming(FrameTiming timing, std::stop_token stop_token = {}) noexcept;

    // 必ず次のフレーム以降の、指定した段階で再開する。FixedUpdate でも、刻みではなくフレームを数える。
    [[nodiscard]] FrameAwaiter NextFrame(FrameTiming timing = FrameTiming::Simulation,
                                         std::stop_token stop_token = {}) noexcept;

    // 呼んだフレームから数えて frame_count 回目の BeginFrame() のあと、指定した段階で再開する。frame_count は 1 以上。
    // FixedUpdate でも、刻みではなくフレームを数える。
    [[nodiscard]] FrameAwaiter DelayFrame(uint32_t frame_count, FrameTiming timing = FrameTiming::Simulation,
                                          std::stop_token stop_token = {});

    // 指定した時間（steady_clock の実時間）より前には再開しない。時間の倍率や一時停止は受けない。
    [[nodiscard]] DelayAwaiter Delay(std::chrono::nanoseconds duration, FrameTiming timing = FrameTiming::Simulation,
                                     std::stop_token stop_token = {}) noexcept;

    template <typename Predicate>
        requires std::predicate<Predicate&>
    [[nodiscard]] ConditionAwaiter<Predicate> WaitUntil(Predicate predicate,
                                                        FrameTiming timing = FrameTiming::Simulation,
                                                        std::stop_token stop_token = {})
    {
        return ConditionAwaiter<Predicate>(std::move(predicate), true, timing, std::move(stop_token));
    }

    template <typename Predicate>
        requires std::predicate<Predicate&>
    [[nodiscard]] ConditionAwaiter<Predicate> WaitWhile(Predicate predicate,
                                                        FrameTiming timing = FrameTiming::Simulation,
                                                        std::stop_token stop_token = {})
    {
        return ConditionAwaiter<Predicate>(std::move(predicate), false, timing, std::move(stop_token));
    }

    // すべてのタスクが終わるのを待つ。受け取った Task の持ち主になる。
    // 同じ型の並びは並びの順の std::vector<T>（Task<> の並びは何も返さない）、型の違う並びは std::tuple<Ts...> を返す。
    // 最初の例外ですぐ投げ直す。残りのタスクは走らせ続け、あとから出た例外は誰も受け取らなかった例外の処理に渡す。
    // 空の並びはプログラムのバグとして Check で止める。
    template <typename T>
        requires TaskValue<T>
    Task<typename Detail::WhenAllReturn<T>::Type> WhenAll(std::vector<Task<T>> tasks)
    {
        Check(!tasks.empty(), "WhenAll に空の並びを渡した");
        Check(std::in_range<uint32_t>(tasks.size()), "WhenAll の要素数が uint32_t に収まらない");
        auto state = std::make_shared<Detail::WhenAllVectorState<T>>(static_cast<uint32_t>(tasks.size()));
        Task<typename Detail::WhenAllReturn<T>::Type> aggregate = state->GetTask();
        for (auto [index, task] : std::views::enumerate(tasks))
        {
            Detail::WatchTask(std::move(task), state, static_cast<uint32_t>(index)).Forget();
        }
        if constexpr (std::is_void_v<T>)
        {
            co_await std::move(aggregate);
        }
        else
        {
            co_return co_await std::move(aggregate);
        }
    }

    template <typename... Ts>
        requires(sizeof...(Ts) >= 1 && ((TaskValue<Ts> && !std::is_void_v<Ts>) && ...))
    Task<std::tuple<Ts...>> WhenAll(Task<Ts>... tasks)
    {
        auto state = std::make_shared<Detail::WhenAllTupleState<Ts...>>();
        Task<std::tuple<Ts...>> aggregate = state->GetTask();
        Detail::StartWhenAllTuple(state, std::index_sequence_for<Ts...>(), tasks...);
        co_return co_await std::move(aggregate);
    }

    // 最初に終わったタスクの添字と値（WhenAnyResult）を返す。Task<> の並びは添字だけを返す。
    // 最初に終わったタスクが例外で終わったときは、その例外を投げる。
    // 負けたタスクは止めずに走らせ続け、あとから出た例外は、キャンセルを除いて、誰も受け取らなかった例外の処理に渡す。
    // 型の違うタスクを並べる形は作らない。空の並びは Check で止める。
    template <typename T>
        requires TaskValue<T>
    Task<typename Detail::WhenAnyReturn<T>::Type> WhenAny(std::vector<Task<T>> tasks)
    {
        Check(!tasks.empty(), "WhenAny に空の並びを渡した");
        Check(std::in_range<uint32_t>(tasks.size()), "WhenAny の要素数が uint32_t に収まらない");
        auto state = std::make_shared<Detail::WhenAnyState<T>>(static_cast<uint32_t>(tasks.size()));
        Task<typename Detail::WhenAnyReturn<T>::Type> aggregate = state->GetTask();
        for (auto [index, task] : std::views::enumerate(tasks))
        {
            Detail::WatchTask(std::move(task), state, static_cast<uint32_t>(index)).Forget();
        }
        co_return co_await std::move(aggregate);
    }

    // ワーカーへ移ってから function を呼び、戻り値を返す。function はコルーチンのフレームに値で持つ。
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

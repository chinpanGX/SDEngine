#pragma once

#include <atomic>
#include <concepts>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <new>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Core/Assert.h"
#include "Core/EngineApi.h"
#include "Core/OperationCanceledException.h"
#include "Core/UnobservedExceptionHandler.h"

namespace SDEngine
{
    namespace Detail
    {
        template <typename T> inline constexpr bool is_span_v = false;

        template <typename T, std::size_t Extent> inline constexpr bool is_span_v<std::span<T, Extent>> = true;
    }

    // Task の T にできる型。void か、ムーブできるオブジェクト型。string_view と span は除く。
    template <typename T>
    concept TaskValue = std::is_void_v<T> || (std::is_object_v<T> && std::move_constructible<T> &&
                                              !std::same_as<std::remove_cv_t<T>, std::string_view> &&
                                              !Detail::is_span_v<std::remove_cv_t<T>>);

    template <TaskValue T = void> class Task;

    namespace Detail
    {
        // 生きているコルーチンのフレームの数。フレームが漏れないことを、単体テストで確かめるために数える。
        // 実体は TaskScheduler.cpp に 1 つだけ置く。inline 変数にすると、exe と DLL が別々に数える。
        SDENGINE_API extern std::atomic<int64_t> live_task_frame_count;

        // Task と TaskVoid のフレームの確保と解放を数える。
        struct TaskFrameCounter
        {
            static void* operator new(std::size_t size)
            {
                live_task_frame_count.fetch_add(1, std::memory_order_relaxed);
                return ::operator new(size);
            }

            static void operator delete(void* pointer, std::size_t size) noexcept
            {
                live_task_frame_count.fetch_sub(1, std::memory_order_relaxed);
                ::operator delete(pointer, size);
            }
        };

        // Task の状態。Running から Awaited（待っている側がいる）か Detached（手放された）へ、
        // どちらからも Done（終わった）へ、一方向に進む。
        enum class TaskState : uint8_t
        {
            Running,
            Awaited,
            Detached,
            Done,
        };

        struct NoValue
        {
        };

        // 結果の置き場所。T が void のときは、値を持たない。
        template <TaskValue T> struct TaskResult
        {
            std::optional<std::conditional_t<std::is_void_v<T>, NoValue, T>> value;
            std::exception_ptr exception;
        };

        // 結果の受け取り口。MSVC は return_value と return_void の両方があるとエラーにする（requires
        // 節では分けられない）ので、 T が void かどうかで基底を分ける。
        template <TaskValue T> class TaskPromiseResult : public TaskFrameCounter
        {
          public:
            template <typename U = T>
                requires std::constructible_from<T, U&&>
            void return_value(U&& value)
            {
                this->result.value.emplace(std::forward<U>(value));
            }

            TaskResult<T> result;
        };

        template <> class TaskPromiseResult<void> : public TaskFrameCounter
        {
          public:
            void return_void() const noexcept
            {
            }

            TaskResult<void> result;
        };

        template <TaskValue T> class TaskPromise : public TaskPromiseResult<T>
        {
          public:
            Task<T> get_return_object() noexcept;

            // 呼んだ時点で動き出す。
            std::suspend_never initial_suspend() const noexcept
            {
                return {};
            }

            struct FinalAwaiter
            {
                bool await_ready() const noexcept
                {
                    return false;
                }

                // 終わりを知らせる。待たれていれば続きへ移り、手放されていればフレームが自分を消す。
                // どちらでもなければ、持ち主（Task）が見つけて消す。
                std::coroutine_handle<> await_suspend(std::coroutine_handle<TaskPromise> handle) const noexcept
                {
                    TaskPromise& promise = handle.promise();
                    const TaskState previous = promise.state.exchange(TaskState::Done, std::memory_order_acq_rel);
                    if (previous == TaskState::Awaited)
                    {
                        return promise.continuation;
                    }
                    if (previous == TaskState::Detached)
                    {
                        // 結果は捨て、例外は誰も受け取らなかった例外の処理に渡す。
                        ReportUnobservedException(promise.result.exception);
                        handle.destroy();
                    }
                    return std::noop_coroutine();
                }

                void await_resume() const noexcept
                {
                }
            };

            FinalAwaiter final_suspend() const noexcept
            {
                return {};
            }

            // std::bad_alloc は保存せずに投げ直す。投げ直した例外は、コルーチンを呼んだ側（再開した側）へ出る。
            // MSVC の動き: 最初に呼んだときに投げ直すと、コンパイラがフレームを壊す（呼んだ側の Task
            // は、壊れる前に手放すだけ）。
            // 再開したときに投げ直すと、フレームは壊されず漏れる。メモリ不足は、確保に失敗したその場で終えるので、
            // 再開したときの bad_alloc は、投げる処理を自分で書いたときだけで、漏れを受け入れる。
            void unhandled_exception()
            {
                try
                {
                    throw;
                }
                catch (const std::bad_alloc&)
                {
                    throw;
                }
                catch (...)
                {
                    this->result.exception = std::current_exception();
                }
            }

            std::atomic<TaskState> state = TaskState::Running;
            std::coroutine_handle<> continuation;
            // continuation を再開せずに破棄するときの関数。待つ側が await_suspend で入れる。
            void (*destroy_continuation)(std::coroutine_handle<>) noexcept = nullptr;
        };

        // 待たれている Task のフレームを破棄するときに、続きのつながりもたどれる promise。
        template <typename Promise>
        concept ChainedPromise = !std::is_void_v<Promise> && requires(Promise& promise) {
            promise.state;
            promise.continuation;
            promise.destroy_continuation;
        };

        // 再開せずに、フレームを破棄する。Task
        // が待たれていれば、待っている側のフレームも続きのつながりをたどって破棄する
        // （続きは再開されないので、放っておくと待っている側のフレームが漏れる）。
        // 実行中（Running）で持ち主の Task がまだ生きているときは、フレームを破棄しない。
        // OperationCanceledException を入れて終わった状態（Done）にし、後始末は持ち主に任せる。
        // 持ち主が破棄されるか co_await したときに片付ける。
        // ワーカーが止まったあとの、持ち主が 1 人のときだけ呼ぶ。
        template <typename Promise> void DestroyFrameChain(std::coroutine_handle<> handle) noexcept
        {
            if constexpr (ChainedPromise<Promise>)
            {
                Promise& promise = std::coroutine_handle<Promise>::from_address(handle.address()).promise();
                // 状態の遷移は比較交換で 1 回にする。
                TaskState expected = TaskState::Running;
                promise.result.exception = std::make_exception_ptr(OperationCanceledException());
                if (promise.state.compare_exchange_strong(expected, TaskState::Done, std::memory_order_acq_rel,
                                                          std::memory_order_acquire))
                {
                    return;
                }
                promise.result.exception = nullptr;
                if (expected == TaskState::Done)
                {
                    return;
                }
                const bool awaited = expected == TaskState::Awaited;
                const std::coroutine_handle<> next = promise.continuation;
                const auto destroy_next = promise.destroy_continuation;
                handle.destroy();
                if (awaited && destroy_next != nullptr)
                {
                    destroy_next(next);
                }
            }
            else
            {
                handle.destroy();
            }
        }

        enum class ContinuationDestructionReason
        {
            SourceAbandoned,
            SchedulerStopped,
        };

        // フレーム内のデストラクタから別の待ち合わせを破棄するときも、連鎖の起点の理由を引き継ぐ。
        // スレッドごとの値。実体は TaskScheduler.cpp に 1 つだけ置き、関数で渡す。
        // thread_local の変数は DLL から export できない。inline 変数にすると、exe と DLL が別々の値を持つ。
        [[nodiscard]] SDENGINE_API ContinuationDestructionReason& CurrentContinuationDestructionReason() noexcept;

        // 列に積む続き。再開せずに捨てるときの破棄の関数を、型が分かるうちに持たせる。
        struct QueuedContinuation
        {
            std::coroutine_handle<> handle;
            void (*destroy)(std::coroutine_handle<>) noexcept = nullptr;

            template <typename Promise>
            [[nodiscard]] static QueuedContinuation Make(std::coroutine_handle<Promise> handle) noexcept
            {
                return {handle, &DestroyFrameChain<Promise>};
            }

            void Destroy(ContinuationDestructionReason reason = CurrentContinuationDestructionReason()) const noexcept
            {
                ContinuationDestructionReason& current = CurrentContinuationDestructionReason();
                const auto previous = std::exchange(current, reason);
                this->destroy(this->handle);
                current = previous;
            }
        };
    }

    // コルーチンの戻り値の型。呼んだ時点で動き出し、co_await で結果を受け取る。
    // ムーブだけできる。co_await は 1 回だけで、2 回目は Check で止める。
    // [[nodiscard]] なので、受け取らずに捨てると警告になる。co_await せずに破棄したときは、
    // 走らせ続けて結果を捨て、OperationCanceledException 以外の例外は
    // 誰も受け取らなかった例外の処理に渡す。
    // コルーチンの引数と T には、string_view と span を使わない。
    template <TaskValue T> class [[nodiscard]] Task
    {
      public:
        using promise_type = Detail::TaskPromise<T>;

        Task() noexcept = default;

        explicit Task(std::coroutine_handle<promise_type> handle) noexcept : handle(handle)
        {
        }

        Task(const Task&) = delete;
        Task& operator=(const Task&) = delete;

        Task(Task&& other) noexcept : handle(std::exchange(other.handle, nullptr))
        {
        }

        Task& operator=(Task&& other) noexcept
        {
            if (this != &other)
            {
                this->Release();
                this->handle = std::exchange(other.handle, nullptr);
            }
            return *this;
        }

        ~Task()
        {
            this->Release();
        }

        class Awaiter
        {
          public:
            explicit Awaiter(std::coroutine_handle<promise_type> handle) noexcept : handle(handle)
            {
            }

            bool await_ready() const noexcept
            {
                return this->handle.promise().state.load(std::memory_order_acquire) == Detail::TaskState::Done;
            }

            // 続きを登録する。登録するまでに終わっていたら、止まらずにそのまま続ける。
            // 終わる側と競合しても、続きは 1 回だけ再開される（状態を 1 回の比較交換で切り替える）。
            template <typename Promise> bool await_suspend(std::coroutine_handle<Promise> continuation) noexcept
            {
                promise_type& promise = this->handle.promise();
                promise.continuation = continuation;
                promise.destroy_continuation = &Detail::DestroyFrameChain<Promise>;
                Detail::TaskState expected = Detail::TaskState::Running;
                return promise.state.compare_exchange_strong(expected, Detail::TaskState::Awaited,
                                                             std::memory_order_acq_rel, std::memory_order_acquire);
            }

            T await_resume()
            {
                // 結果を取り出したあとで、フレームを壊す。
                struct FrameDestroyer
                {
                    std::coroutine_handle<promise_type> handle;

                    ~FrameDestroyer()
                    {
                        this->handle.destroy();
                    }
                } destroyer{std::exchange(this->handle, nullptr)};

                promise_type& promise = destroyer.handle.promise();
                if (promise.result.exception != nullptr)
                {
                    std::rethrow_exception(promise.result.exception);
                }
                if constexpr (!std::is_void_v<T>)
                {
                    return std::move(*promise.result.value);
                }
            }

          private:
            std::coroutine_handle<promise_type> handle;
        };

        // co_await は 1 回だけ。2 回目は、プログラムのバグとして止める。
        Awaiter operator co_await()
        {
            Check(this->handle != nullptr, "Task を 2 回 co_await した、または空の Task を co_await した");
            return Awaiter(std::exchange(this->handle, nullptr));
        }

      private:
        // 受け取らずに手放す。動いていれば走らせ続け、終わったときにフレームが自分を消す。
        // すでに終わっていれば、例外を渡してから消す。
        void Release() noexcept
        {
            if (this->handle == nullptr)
            {
                return;
            }
            const std::coroutine_handle<promise_type> released = std::exchange(this->handle, nullptr);
            promise_type& promise = released.promise();
            Detail::TaskState expected = Detail::TaskState::Running;
            if (promise.state.compare_exchange_strong(expected, Detail::TaskState::Detached, std::memory_order_acq_rel,
                                                      std::memory_order_acquire))
            {
                return;
            }
            Detail::ReportUnobservedException(promise.result.exception);
            released.destroy();
        }

        std::coroutine_handle<promise_type> handle;
    };

    namespace Detail
    {
        template <TaskValue T> Task<T> TaskPromise<T>::get_return_object() noexcept
        {
            return Task<T>(std::coroutine_handle<TaskPromise>::from_promise(*this));
        }
    }
}

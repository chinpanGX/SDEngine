#pragma once

#include <atomic>
#include <concepts>
#include <coroutine>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>

#include "Core/Assert.h"
#include "Core/OperationCanceledException.h"
#include "Core/Task.h"

namespace SDEngine
{
    template <typename T = void>
        requires TaskValue<T>
    class TaskCompletionSource;

    namespace Detail
    {
        struct CompletionSourceAccess
        {
            template <typename T>
                requires TaskValue<T>
            static void Abandon(TaskCompletionSource<T>& source) noexcept
            {
                source.Abandon();
            }
        };

        // TaskCompletionSource と、その Task の中で待つコルーチンが共有する状態。
        template <typename T>
            requires TaskValue<T>
        class CompletionState
        {
          public:
            struct StoredValue
            {
                using Type = std::conditional_t<std::is_void_v<T>, NoValue, T>;

                template <typename U>
                    requires std::constructible_from<Type, U&&>
                explicit StoredValue(U&& input) : value(std::forward<U>(input))
                {
                }

                Type value;
            };

            struct StoredResult
            {
                std::unique_ptr<StoredValue> value;
                std::exception_ptr exception;
            };

            void TakeTask() noexcept
            {
                Check(!this->task_taken.exchange(true, std::memory_order_relaxed),
                      "TaskCompletionSource の GetTask を 2 回呼んだ");
            }

            // 完了させる。すでに完了していれば何もせずに false を返す（fill は呼ばない）。
            // 待っているコルーチンの再開は、ロックを外してから行う（再開した先が状態に触れても詰まらないように）。
            template <typename Fill>
                requires std::invocable<Fill&, StoredResult&>
            bool Complete(Fill&& fill)
            {
                if (this->IsCompleted())
                {
                    return false;
                }
                // 値の構築から同じ完了元に再入できるよう、ロックの外で構築し、公開時に完了を確かめ直す。
                StoredResult pending;
                fill(pending);

                QueuedContinuation next;
                {
                    std::lock_guard lock(this->mutex);
                    if (this->closed)
                    {
                        return false;
                    }
                    this->result.emplace(std::move(pending));
                    this->closed = true;
                    next = std::exchange(this->continuation, {});
                }
                if (next.handle)
                {
                    next.handle.resume();
                }
                return true;
            }

            void Abandon() noexcept
            {
                QueuedContinuation next;
                {
                    std::lock_guard lock(this->mutex);
                    this->closed = true;
                    next = std::exchange(this->continuation, {});
                }
                // フレームの破棄から別の待ち合わせに伝わるため、ロックの外でたどる（D-ENG-66）。
                if (next.handle)
                {
                    next.Destroy();
                }
            }

            // 続きを登録する。登録するまでに完了していたら false を返し、止まらずにそのまま続ける。
            bool Register(QueuedContinuation next)
            {
                std::lock_guard lock(this->mutex);
                if (this->closed)
                {
                    return false;
                }
                this->continuation = next;
                return true;
            }

            [[nodiscard]] bool IsCompleted() const
            {
                std::lock_guard lock(this->mutex);
                return this->closed;
            }

            // 完了したあとは書き換わらないので、ロックなしで読める。
            const std::optional<StoredResult>& GetResult() const noexcept
            {
                return this->result;
            }

          private:
            std::atomic<bool> task_taken = false;
            mutable std::mutex mutex;
            bool closed = false;
            QueuedContinuation continuation;
            std::optional<StoredResult> result;
        };

        template <typename T>
            requires TaskValue<T>
        class CompletionAwaiter
        {
          public:
            explicit CompletionAwaiter(std::shared_ptr<CompletionState<T>> state) noexcept : state(std::move(state))
            {
            }

            bool await_ready() const
            {
                return this->state->IsCompleted();
            }

            template <typename Promise> bool await_suspend(std::coroutine_handle<Promise> handle) const
            {
                return this->state->Register(QueuedContinuation::Make(handle));
            }

            T await_resume() const
            {
                const auto& result = this->state->GetResult();
                if (!result.has_value())
                {
                    // 待機の登録より先に破棄された場合は、破棄する側に続きが渡っていない。
                    throw OperationCanceledException();
                }
                if (result->exception != nullptr)
                {
                    std::rethrow_exception(result->exception);
                }
                if constexpr (!std::is_void_v<T>)
                {
                    return std::move(result->value->value);
                }
            }

          private:
            std::shared_ptr<CompletionState<T>> state;
        };

        // 状態を値で受ける（コルーチンの引数は持ち主になる型にする。D-ENG-30）。
        template <typename T>
            requires TaskValue<T>
        Task<T> WaitForCompletion(std::shared_ptr<CompletionState<T>> state)
        {
            if constexpr (std::is_void_v<T>)
            {
                co_await CompletionAwaiter<T>(std::move(state));
            }
            else
            {
                co_return co_await CompletionAwaiter<T>(std::move(state));
            }
        }
    }

    // 外から完了させる Task<T> を作る（D-ENG-55）。
    // 完了させる関数はどのスレッドから呼んでもよく、待っている側は完了させたスレッドで再開する（D-ENG-28）。
    // すでに完了していれば何もせずに false を返す。2 回目は正常に起こりうるので、アサートにしない。
    // 完了させる前に破棄すると、待っている側も再開せずに破棄する（D-ENG-66）。
    template <typename T>
        requires TaskValue<T>
    class TaskCompletionSource
    {
      public:
        TaskCompletionSource() = default;
        TaskCompletionSource(const TaskCompletionSource&) = delete;
        TaskCompletionSource& operator=(const TaskCompletionSource&) = delete;
        TaskCompletionSource(TaskCompletionSource&&) noexcept = default;
        TaskCompletionSource& operator=(TaskCompletionSource&& other) noexcept
        {
            if (this != &other)
            {
                TaskCompletionSource previous(std::move(*this));
                this->state = std::move(other.state);
            }
            return *this;
        }

        ~TaskCompletionSource()
        {
            this->Abandon();
        }

        // 1 回だけ呼べる。2 回目は Check で止める。
        Task<T> GetTask()
        {
            Check(this->state != nullptr, "移動済みの TaskCompletionSource の GetTask を呼んだ");
            this->state->TakeTask();
            return Detail::WaitForCompletion<T>(this->state);
        }

        template <typename U = T>
            requires(!std::is_void_v<T> && std::constructible_from<T, U &&>)
        bool TrySetResult(U&& value)
        {
            const auto completion = this->state;
            return completion->Complete([&value](StoredResult& result) {
                result.value =
                    std::make_unique<typename Detail::CompletionState<T>::StoredValue>(std::forward<U>(value));
            });
        }

        bool TrySetResult()
            requires std::is_void_v<T>
        {
            return this->state->Complete([](StoredResult&) {});
        }

        bool TrySetException(std::exception_ptr exception)
        {
            Check(exception != nullptr, "TrySetException に空の exception_ptr を渡した");
            return this->state->Complete([&exception](StoredResult& result) { result.exception = exception; });
        }

        // OperationCanceledException で完了させる。
        bool TrySetCanceled()
        {
            return this->TrySetException(std::make_exception_ptr(OperationCanceledException()));
        }

      private:
        friend struct Detail::CompletionSourceAccess;
        using StoredResult = typename Detail::CompletionState<T>::StoredResult;

        void Abandon() noexcept
        {
            if (this->state)
            {
                this->state->Abandon();
            }
        }

        std::shared_ptr<Detail::CompletionState<T>> state = std::make_shared<Detail::CompletionState<T>>();
    };
}

#pragma once

#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <type_traits>
#include <utility>

#include "Core/OperationCanceledException.h"
#include "Core/Task.h"
#include "Core/TaskVoid.h"

namespace SDEngine
{
    class TaskScheduler;

    namespace Detail
    {
        [[nodiscard]] TaskScheduler& GetSyncWaitScheduler();

        // SyncWait が完了を待つための印。
        class SyncWaitSignal
        {
          public:
            void Set();

            // メインスレッドで呼んだときは、待つあいだ RunMainThreadQueue() を回す。
            // ほかのスレッドでは、Set() まで止まって待つ。
            void Wait(TaskScheduler& scheduler);

          private:
            std::mutex mutex;
            std::condition_variable condition;
            bool done = false;
        };

        template <typename T>
            requires TaskValue<T>
        struct SyncWaitState
        {
            SyncWaitSignal signal;
            TaskResult<T> result;
        };

        // 結果と例外を state に入れ、印を立てる。state は SyncWait が待っているあいだは消えないが、
        // 印を立てたあとに SyncWait が先に終わっても困らないよう、共有で持つ。
        template <typename T>
            requires TaskValue<T>
        TaskVoid RunSyncWait(Task<T> task, std::shared_ptr<SyncWaitState<T>> state)
        {
            // D-ENG-66 でフレームが再開されずに破棄されても、待機するスレッドには完了を知らせる。
            struct NotifyOnAbandon
            {
                SyncWaitState<T>* pending;

                ~NotifyOnAbandon()
                {
                    if (this->pending != nullptr)
                    {
                        this->pending->result.exception = std::make_exception_ptr(OperationCanceledException());
                        this->pending->signal.Set();
                    }
                }
            } notify{state.get()};

            try
            {
                if constexpr (std::is_void_v<T>)
                {
                    co_await std::move(task);
                    state->result.value.emplace();
                }
                else
                {
                    T value = co_await std::move(task);
                    state->result.value.emplace(std::move(value));
                }
            }
            catch (const std::bad_alloc&)
            {
                notify.pending = nullptr;
                throw;
            }
            catch (...)
            {
                state->result.exception = std::current_exception();
            }
            notify.pending = nullptr;
            state->signal.Set();
        }
    }

    // コルーチンでない所から Task を待ち、結果を返すか例外を投げ直す（D-ENG-55）。テストと起動時だけで使う。
    // メインループの中では使わない。TaskScheduler を作ってから呼ぶ。
    // メインスレッドで待つあいだは RunMainThreadQueue()（切り替えの列だけ）を回す。
    // 段階とフレームは進めないので、フレームや時間や条件を待つタスクは終わらない。
    // RunTiming() や RunMainThreadQueue() の中（再開された続きの中）から呼んだときは、Check で止める。
    // スレッドプールのワーカーから呼んだときも、Check で止める（D-ENG-67）。
    template <typename T>
        requires TaskValue<T>
    T SyncWait(Task<T> task)
    {
        TaskScheduler& scheduler = Detail::GetSyncWaitScheduler();
        auto state = std::make_shared<Detail::SyncWaitState<T>>();
        Detail::RunSyncWait(std::move(task), state).Forget();
        state->signal.Wait(scheduler);
        if (state->result.exception != nullptr)
        {
            std::rethrow_exception(state->result.exception);
        }
        if constexpr (!std::is_void_v<T>)
        {
            return std::move(*state->result.value);
        }
    }
}

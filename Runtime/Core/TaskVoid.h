#pragma once

#include <coroutine>
#include <exception>
#include <new>

#include "Core/Task.h"
#include "Core/UnobservedExceptionHandler.h"

namespace SDEngine
{
    // 待たずに走らせるコルーチンの戻り値。呼んだ時点で動き出し、終わるとフレームが自分を消す。
    // [[nodiscard]] なので、受け取って .Forget() を呼ぶ形にする。
    // 例外は誰も受け取らなかった例外の処理に渡す。OperationCanceledException
    // は渡さない（非同期のタスクは、例外を捕まえる境目の 1 つ）。 コルーチンの引数には、string_view と span
    // を使わない。
    class [[nodiscard]] TaskVoid
    {
      public:
        class promise_type : public Detail::TaskFrameCounter
        {
          public:
            TaskVoid get_return_object() const noexcept
            {
                return {};
            }

            std::suspend_never initial_suspend() const noexcept
            {
                return {};
            }

            std::suspend_never final_suspend() const noexcept
            {
                return {};
            }

            // std::bad_alloc は投げ直す。最初に呼んだときに投げ直すと、MSVC はコンパイラがフレームを壊す。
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
                    Detail::ReportUnobservedException(std::current_exception());
                }
            }

            void return_void() const noexcept
            {
            }
        };

        // 走らせる印。呼んだ時点で動き出しているので、何もしない。例外の扱いは promise_type が行う。
        void Forget() const noexcept
        {
        }
    };
}

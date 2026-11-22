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
    // 例外は誰も受け取らなかった例外の処理に渡す。OperationCanceledException は渡さない（D-ENG-24 の「非同期のタスク」の境目）。
    // コルーチンの引数には、string_view と span を使わない（D-ENG-30）。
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

            // std::bad_alloc は投げ直す（D-ENG-41）。最初に呼んだときに投げ直すと、MSVC はコンパイラがフレームを壊す。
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

#pragma once

#include <exception>

namespace SDEngine
{
    // 誰も受け取らなかった例外（.Forget() した TaskVoid の例外、co_await せずに破棄した Task の例外）を受け取る関数。
    // 既定の処理は、DescribeException() の文をエラーのログに書く。どのスレッドからも呼ばれる（D-ENG-55）。
    using UnobservedExceptionHandler = void (*)(const std::exception_ptr& exception);

    // 差し替える。nullptr を渡すと既定の処理に戻す。戻り値は、それまでの処理（既定なら nullptr）。
    UnobservedExceptionHandler SetUnobservedExceptionHandler(UnobservedExceptionHandler handler) noexcept;

    namespace Detail
    {
        // OperationCanceledException 以外なら、今の処理に渡す。キャンセルは、誰も受け取らなくても報告しない。
        void ReportUnobservedException(const std::exception_ptr& exception);
    }
}

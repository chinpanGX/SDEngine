#include "pch.h"
#include "Core/UnobservedExceptionHandler.h"

#include "Core/Log.h"
#include "Core/OperationCanceledException.h"
#include "Core/TerminateHandler.h"

namespace SDEngine
{
    namespace
    {
        std::atomic<UnobservedExceptionHandler> custom_handler = nullptr;

        void HandleByDefault(const std::exception_ptr& exception)
        {
            LogError(std::format("[SDEngine] 誰も受け取らなかった例外: {}", DescribeException(exception)));
        }

        [[nodiscard]] bool IsCancellation(const std::exception_ptr& exception)
        {
            try
            {
                std::rethrow_exception(exception);
            }
            catch (const OperationCanceledException&)
            {
                return true;
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                return false;
            }
        }
    }

    UnobservedExceptionHandler SetUnobservedExceptionHandler(UnobservedExceptionHandler handler) noexcept
    {
        return custom_handler.exchange(handler);
    }

    namespace Detail
    {
        void ReportUnobservedException(const std::exception_ptr& exception)
        {
            if (exception == nullptr || IsCancellation(exception))
            {
                return;
            }
            const UnobservedExceptionHandler handler = custom_handler.load();
            if (handler != nullptr)
            {
                handler(exception);
                return;
            }
            try
            {
                HandleByDefault(exception);
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                // ログを書く途中の失敗で、さらに例外を出さない（呼び出し元は noexcept）。デバッガーの出力へ固定の文だけ書く。
                OutputDebugStringA("[SDEngine] 誰も受け取らなかった例外を、ログに書けなかった\n");
            }
        }
    }
}

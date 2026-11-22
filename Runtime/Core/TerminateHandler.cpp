#include "pch.h"
#include "Core/TerminateHandler.h"

#include <stacktrace>
#include <typeinfo>

#include "Core/FatalError.h"

namespace SDEngine
{
    namespace
    {
        [[noreturn]] void OnTerminate() noexcept
        {
            Detail::EnterFatalError();
            // メモリ不足（bad_alloc）で落ちるときは、内容を組み立てる処理もまた確保に失敗しうる。
            // 先に確保しない固定の文を書き、内容と呼び出し履歴は取れたら足す（D-ENG-48）。
            Detail::WriteErrorLog("[SDEngine] 捕まえていない例外で終了\n");
            try
            {
                // MSVC は、捕まえていない例外では巻き戻す前に terminate を呼ぶ。
                // そのため、呼び出し履歴に投げた場所が残る。
                Detail::WriteErrorLog(std::format("  例外: {}\n  呼び出し履歴:\n{}\n",
                                                  DescribeException(std::current_exception()),
                                                  std::to_string(std::stacktrace::current(1))));
            }
            catch (...)
            {
                Detail::WriteErrorLog("  （例外の内容と呼び出し履歴は、メモリが足りず取れなかった）\n");
            }
            Detail::AbortAfterFatalError();
        }
    }

    void InstallTerminateHandler() noexcept
    {
        std::set_terminate(OnTerminate);
    }

    std::string DescribeException(const std::exception_ptr& exception)
    {
        if (!exception)
        {
            return "例外なし";
        }
        try
        {
            std::rethrow_exception(exception);
        }
        catch (const std::exception& error)
        {
            return std::format("{}: {}", typeid(error).name(), error.what());
        }
        catch (...)
        {
            return "不明な例外（std::exception ではない）";
        }
    }
}

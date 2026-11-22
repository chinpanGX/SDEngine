#include "pch.h"
#include "Core/Assert.h"

#include <stacktrace>

#include "Core/FatalError.h"

namespace SDEngine
{
    namespace
    {
        std::atomic<AssertionHandler> custom_handler = nullptr;

        [[noreturn]] void HandleByDefault(std::string_view message, const std::source_location& location)
        {
            Detail::EnterFatalError();
            // メッセージは確保せずに先に書き、場所と呼び出し履歴は取れたら足す（D-ENG-48）。
            Detail::WriteErrorLog("[SDEngine] アサートの失敗: ");
            Detail::WriteErrorLog(message);
            Detail::WriteErrorLog("\n");
            try
            {
                // 呼び出し履歴の先頭のこの関数は飛ばす。その次の ReportAssertionFailure と Check は残る
                // （インライン展開で数が変わるので、飛ばす数は合わせない）。失敗の場所は「場所」の行で分かる。
                Detail::WriteErrorLog(std::format("  場所: {}({}) {}\n  呼び出し履歴:\n{}\n", location.file_name(),
                                                  location.line(), location.function_name(),
                                                  std::to_string(std::stacktrace::current(1))));
            }
            catch (...)
            {
                Detail::WriteErrorLog("  （場所と呼び出し履歴は、メモリが足りず取れなかった）\n");
            }
            Detail::AbortAfterFatalError();
        }
    }

    AssertionHandler SetAssertionHandler(AssertionHandler handler) noexcept
    {
        return custom_handler.exchange(handler);
    }

    namespace Detail
    {
        void ReportAssertionFailure(std::string_view message, const std::source_location& location)
        {
            const AssertionHandler handler = custom_handler.load();
            if (handler != nullptr)
            {
                handler(message, location);
                return;
            }
            HandleByDefault(message, location);
        }
    }
}

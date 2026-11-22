#include "pch.h"
#include "Core/Thread.h"

#include "Core/FatalError.h"
#include "Core/StringConversion.h"
#include "Core/TerminateHandler.h"

namespace SDEngine::Detail
{
    void PrepareCurrentThread(std::string_view name)
    {
        InstallTerminateHandler();

        // スレッド名は PIX とデバッガで見るためのもの。付けられなくても動きは変わらないので、失敗は無視する。
        static_cast<void>(SetThreadDescription(GetCurrentThread(), ToWide(name).c_str()));
    }

    void ReportThreadException(std::string_view name, const std::exception_ptr& exception)
    {
        WriteErrorLog(std::format("[SDEngine] スレッド「{}」で捕まえた例外: {}\n", name, DescribeException(exception)));
    }
}

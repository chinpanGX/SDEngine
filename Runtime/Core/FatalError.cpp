#include "pch.h"
#include "Core/FatalError.h"

#include <cstdio>
#include <cstdlib>

namespace SDEngine::Detail
{
    void WriteErrorLog(std::string_view text) noexcept
    {
        std::fwrite(text.data(), 1, text.size(), stderr);
        std::fflush(stderr);

        // デバッガは別のプロセスなので、A 版に渡した UTF-8 をデバッガ側の文字コードで読んで化けることがある。
        // そこで UTF-16 にして W 版に渡す。確保しないよう、固定のバッファに区切って変換する。
        // 文字の途中で区切ると化けるので、区切りは文字の境目まで戻す。
        constexpr uint64_t CHUNK_BYTES = 255;
        std::array<wchar_t, CHUNK_BYTES + 1> wide{};
        uint64_t offset = 0;
        while (offset < text.size())
        {
            const uint64_t max_count = std::min<uint64_t>(text.size() - offset, CHUNK_BYTES);
            uint64_t count = max_count;
            while (count > 0 && offset + count < text.size() &&
                   (static_cast<uint8_t>(text[offset + count]) & 0xC0) == 0x80)
            {
                --count;
            }
            if (count == 0)
            {
                count = max_count;
            }
            const int32_t length = MultiByteToWideChar(CP_UTF8, 0, text.data() + offset, static_cast<int32_t>(count),
                                                       wide.data(), static_cast<int32_t>(wide.size() - 1));
            wide[static_cast<uint64_t>(length)] = L'\0';
            OutputDebugStringW(wide.data());
            offset += count;
        }
    }

    void EnterFatalError() noexcept
    {
        static std::atomic<uint32_t> owner_thread = 0;

        const uint32_t current_thread = GetCurrentThreadId();
        uint32_t expected = 0;
        if (owner_thread.compare_exchange_strong(expected, current_thread))
        {
            return;
        }
        if (expected == current_thread)
        {
            AbortAfterFatalError();
        }
        // 最初のスレッドが std::abort() でプロセスを終えるまで待つ。
        for (;;)
        {
            Sleep(INFINITE);
        }
    }

    void AbortAfterFatalError() noexcept
    {
        if (IsDebuggerPresent())
        {
            __debugbreak();
        }

        // Debug の CRT は abort() でダイアログを出し、Release は Windows のエラー報告を呼ぶ。
        // どちらも人がいない実行（RunTests.bat、ヘッドレス）を止めるので、出さずにすぐ終える（D-ENG-48）。
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        std::abort();
    }
}

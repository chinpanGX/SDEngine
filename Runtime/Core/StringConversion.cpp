#include "pch.h"
#include "Core/StringConversion.h"

#include "Core/Assert.h"

namespace SDEngine
{
    // フラグに 0 を渡すと、Windows は不正な並びを U+FFFD に置き換える（MB_ERR_INVALID_CHARS を付けると失敗になる）。
    // Win32 の関数は長さを int で受けるので、それを超える文字列はバグとして止める。

    std::wstring ToWide(std::string_view utf8)
    {
        if (utf8.empty())
        {
            return {};
        }
        Check(utf8.size() <= static_cast<uint64_t>(INT32_MAX), "ToWide に渡した文字列が長すぎる");
        const int32_t source_length = static_cast<int32_t>(utf8.size());

        const int32_t length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), source_length, nullptr, 0);
        Check(length > 0, "ToWide の変換に失敗した");
        std::wstring result(static_cast<uint64_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), source_length, result.data(), length);
        return result;
    }

    std::string ToUtf8(std::wstring_view utf16)
    {
        if (utf16.empty())
        {
            return {};
        }
        Check(utf16.size() <= static_cast<uint64_t>(INT32_MAX), "ToUtf8 に渡した文字列が長すぎる");
        const int32_t source_length = static_cast<int32_t>(utf16.size());

        const int32_t length =
            WideCharToMultiByte(CP_UTF8, 0, utf16.data(), source_length, nullptr, 0, nullptr, nullptr);
        // 出力は入力の最大 3 倍になるので、入力が int に収まっても、出力が収まらずに失敗することがある。
        Check(length > 0, "ToUtf8 の変換に失敗した");
        std::string result(static_cast<uint64_t>(length), '\0');
        WideCharToMultiByte(CP_UTF8, 0, utf16.data(), source_length, result.data(), length, nullptr, nullptr);
        return result;
    }
}

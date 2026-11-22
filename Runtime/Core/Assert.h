#pragma once

#include <source_location>
#include <string_view>

namespace SDEngine
{
    // Debug かどうか。重いチェックを if constexpr (SDEngine::IS_DEBUG) で囲み、Release では評価もしない（D-ENG-22）。
#ifdef _DEBUG
    inline constexpr bool IS_DEBUG = true;
#else
    inline constexpr bool IS_DEBUG = false;
#endif

    // アサートの失敗を受け取る関数。既定の処理は、ログを書き、デバッガが付いていれば止め、付いていなければ終える。
    // 失敗したときの動きを単体テストで確かめるために、差し替えられるようにしてある。
    using AssertionHandler = void (*)(std::string_view message, const std::source_location& location);

    // 差し替える。nullptr を渡すと既定の処理に戻す。戻り値は、それまでの処理（既定なら nullptr）。
    AssertionHandler SetAssertionHandler(AssertionHandler handler) noexcept;

    namespace Detail
    {
        void ReportAssertionFailure(std::string_view message, const std::source_location& location);
    }

    // Release でも確かめる。軽くて大事なチェックに使う。message は固定の文字列にする（条件の式はログに残らない）。
    inline void Check(bool condition, std::string_view message,
                      std::source_location location = std::source_location::current())
    {
        if (!condition) [[unlikely]]
        {
            Detail::ReportAssertionFailure(message, location);
        }
    }

    // Debug だけで確かめる。Release では失敗を報告しないが、引数の式は評価される。
    // 重い式は if constexpr (SDEngine::IS_DEBUG) で囲む。
    inline void Assert(bool condition, std::string_view message,
                       std::source_location location = std::source_location::current())
    {
        if constexpr (IS_DEBUG)
        {
            if (!condition) [[unlikely]]
            {
                Detail::ReportAssertionFailure(message, location);
            }
        }
    }
}

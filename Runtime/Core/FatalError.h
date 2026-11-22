#pragma once

#include <string_view>

namespace SDEngine::Detail
{
    // Core の中だけで使う、エラーのログの書き出し。ログの仕組みができるまでの間、標準エラーとデバッガの出力に書く。
    // メモリ不足で落ちるときにも書けるよう、ヒープを確保しない（D-ENG-48）。
    void WriteErrorLog(std::string_view text) noexcept;

    // 続けられない失敗のログを書き始める前に呼ぶ。複数のスレッドが同時に落ちたとき、ログが混ざらないよう、
    // 最初のスレッドだけを通し、ほかのスレッドは最初のスレッドがプロセスを終えるまで止めておく。
    // 同じスレッドが入り直したとき（ログを書く途中で落ちたとき）は、ログを諦めてすぐに終える。
    void EnterFatalError() noexcept;

    // 続けられない失敗（アサートの失敗、捕まえていない例外）の最後の処理。ログを書いたあとに呼ぶ。
    // デバッガが付いていれば止め、付いていなければダイアログを出さずに std::abort() で終える。
    [[noreturn]] void AbortAfterFatalError() noexcept;
}

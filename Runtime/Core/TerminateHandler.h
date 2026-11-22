#pragma once

#include <exception>
#include <string>

namespace SDEngine
{
    // 捕まえていない例外で落ちるときに、例外の内容と呼び出し履歴をログに書いてから終える処理を登録する（D-ENG-24、D-ENG-34）。
    // exe の main の最初で 1 回呼ぶ。
    void InstallTerminateHandler() noexcept;

    // 例外の内容を、ログに書く 1 行の文字列にする。std::exception なら型の名前と what()、それ以外は「不明な例外」。
    [[nodiscard]] std::string DescribeException(const std::exception_ptr& exception);
}

#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace SDEngine::Tests
{
    struct ChildProcessResult
    {
        int32_t exit_code = 0;
        std::string output;
    };

    // このテストの exe を別のプロセスで起動し、skip の印が付いたテストケースを 1 つだけ実行する。
    // プロセスを終わらせる処理（アサートの失敗、捕まえていない例外）は、同じプロセスの中では確かめられないため。
    // 標準出力と標準エラーをまとめて返す。
    // 30 秒で終わらなければ止めて、exit_code を -2 にする（ダイアログで止まっても、テスト全体が止まらないように）。
    [[nodiscard]] ChildProcessResult RunTestCaseInChildProcess(std::string_view test_case_name);

    // exe を別のプロセスで起動し、終わるのを待つ。標準出力と標準エラーをまとめて返す。
    // 30 秒で終わらなければ止めて、exit_code を -2 にする。
    [[nodiscard]] ChildProcessResult RunChildProcess(const std::filesystem::path& exe_path,
                                                     std::span<const std::string> arguments);

    // 上と同じで、打ち切るまでの時間を渡す（長い描画を待つテスト用）。
    [[nodiscard]] ChildProcessResult RunChildProcess(const std::filesystem::path& exe_path,
                                                     std::span<const std::string> arguments,
                                                     uint32_t timeout_milliseconds);

    // 子プロセスで実行するテストケースの最初に呼ぶ。子プロセスでなければ false を返すので、何もせずに戻る
    // （--no-skip を付けて手で実行したときに、テスト全体が止まらないように）。
    // 子プロセスなら、doctest が差し替えた abort の扱い（SIGABRT の処理、abort の表示、エラーの表示）を既定に戻す。
    // 既定に戻すと、エンジンの処理がダイアログを出さずに終えることを、本当に確かめられる。
    [[nodiscard]] bool PrepareChildTestCase();
}

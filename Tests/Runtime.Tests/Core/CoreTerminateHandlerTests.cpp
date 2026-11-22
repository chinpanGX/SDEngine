#include <exception>
#include <stdexcept>
#include <string>
#include <thread>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Core/TerminateHandler.h"

namespace
{
    [[noreturn]] void ThrowUncaught()
    {
        throw std::runtime_error("捕まえない例外の確認");
    }

    void CheckTerminateHandlerOutput(const SDEngine::Tests::ChildProcessResult& result)
    {
        INFO(result.output);
        // 子のテストケースが doctest の abort の扱いを既定に戻すので、エンジンの処理が std::abort() まで届けば 3
        // で終わる。 ダイアログが出ると 30 秒で止められ、-2 になる（D-ENG-48）。
        CHECK(result.exit_code == 3);
        // 呼び出し履歴の行には、モジュール名（Runtime_Tests!）が付く。見出しだけでなく中身があることを確かめる（D-ENG-34）。
        CHECK(result.output.find("Runtime_Tests!") != std::string::npos);
        CHECK(result.output.find("runtime_error") != std::string::npos);
        CHECK(result.output.find("捕まえない例外の確認") != std::string::npos);
        CHECK(result.output.find("呼び出し履歴") != std::string::npos);
    }
}

TEST_CASE("DescribeException gives the type and what() of a std::exception")
{
    const std::string text = SDEngine::DescribeException(std::make_exception_ptr(std::runtime_error("broken meta")));

    CHECK(text.find("runtime_error") != std::string::npos);
    CHECK(text.find("broken meta") != std::string::npos);
}

TEST_CASE("DescribeException reports an exception that is not a std::exception as unknown")
{
    const std::string text = SDEngine::DescribeException(std::make_exception_ptr(42));

    CHECK(text.find("不明な例外") != std::string::npos);
}

TEST_CASE("DescribeException reports a null exception_ptr")
{
    const std::string text = SDEngine::DescribeException(nullptr);

    CHECK(text.find("例外なし") != std::string::npos);
}

// noexcept の関数の外へ出た例外は std::terminate() を呼ぶ。プロセスが終わるので、子プロセスでだけ実行する。
// doctest はテストケースを走らせるあいだ自分の処理に差し替えるので、テストケースの中で登録し直す。
TEST_CASE("child: uncaught exception on the main thread" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::InstallTerminateHandler();
    []() noexcept { ThrowUncaught(); }();
}

TEST_CASE("the terminate handler logs an uncaught exception on the main thread, then aborts")
{
    CheckTerminateHandlerOutput(
        SDEngine::Tests::RunTestCaseInChildProcess("child: uncaught exception on the main thread"));
}

// MSVC では std::set_terminate() の処理はスレッドごとに持つので、新しいスレッドでは登録し直す必要がある。
// InstallTerminateHandler だけを確かめるため、StartThread を通さずに std::thread を直接作る。
TEST_CASE("child: uncaught exception on a thread that installed the handler" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    std::thread thread([] {
        SDEngine::InstallTerminateHandler();
        ThrowUncaught();
    });
    thread.join();
}

TEST_CASE("the terminate handler logs an uncaught exception on a thread that installed it, then aborts")
{
    CheckTerminateHandlerOutput(
        SDEngine::Tests::RunTestCaseInChildProcess("child: uncaught exception on a thread that installed the handler"));
}

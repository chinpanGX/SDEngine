#include <atomic>
#include <cstdint>
#include <cstdio>
#include <new>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>

#include <doctest/doctest.h>
#include <windows.h>

#include "Common/ChildProcess.h"
#include "Core/Thread.h"

TEST_CASE("StartThread runs the function on another thread and passes a stop_token")
{
    std::atomic<bool> ran_on_other_thread = false;
    std::atomic<bool> saw_stop = false;
    const std::thread::id main_thread = std::this_thread::get_id();

    std::jthread thread = SDEngine::StartThread("SD test worker", [&](std::stop_token stop_token) {
        ran_on_other_thread = std::this_thread::get_id() != main_thread;
        while (!stop_token.stop_requested())
        {
            std::this_thread::yield();
        }
        saw_stop = true;
    });
    thread.request_stop();
    thread.join();

    CHECK(ran_on_other_thread);
    CHECK(saw_stop);
}

TEST_CASE("StartThread names the thread")
{
    std::wstring description;
    SDEngine::StartThread("SD test 名前", [&](std::stop_token) {
        PWSTR raw = nullptr;
        if (SUCCEEDED(GetThreadDescription(GetCurrentThread(), &raw)))
        {
            description = raw;
            LocalFree(raw);
        }
    }).join();

    CHECK(description == L"SD test 名前");
}

// 例外で終わったスレッドのあとも、プロセスが続くことを確かめる。標準エラーのログを見るので、子プロセスで実行する。
TEST_CASE("child: exception on a thread is caught at the boundary" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::StartThread("BoundaryTest", [](std::stop_token) {
        throw std::runtime_error("スレッドの境目の確認");
    }).join();
    std::printf("スレッドのあとも続いた\n");
    std::fflush(stdout);
}

TEST_CASE("an exception on a StartThread thread is logged with the thread name and the process continues")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: exception on a thread is caught at the boundary");

    INFO(result.output);
    CHECK(result.exit_code == 0);
    CHECK(result.output.find("BoundaryTest") != std::string::npos);
    CHECK(result.output.find("スレッドの境目の確認") != std::string::npos);
    CHECK(result.output.find("スレッドのあとも続いた") != std::string::npos);
}

TEST_CASE("child: bad_alloc on a thread reaches the terminate handler" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::StartThread("BadAllocTest", [](std::stop_token) { throw std::bad_alloc(); }).join();
}

TEST_CASE("bad_alloc on a StartThread thread is not caught and the terminate handler logs it")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: bad_alloc on a thread reaches the terminate handler");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    // 呼び出し履歴の行には、モジュール名（Runtime_Tests!）が付く。見出しだけでなく中身があることを確かめる（D-ENG-34）。
    CHECK(result.output.find("Runtime_Tests!") != std::string::npos);
    CHECK(result.output.find("bad_alloc") != std::string::npos);
    CHECK(result.output.find("呼び出し履歴") != std::string::npos);
}

// メモリの確保に失敗したら、その場所でログを書いて終える（D-ENG-49）。
// bad_alloc を投げて境目で投げ直すと、確保した場所が呼び出し履歴から消えるため。
// 確保の処理はプロセス全体に効くので、StartThread のスレッドでも確かめる。
namespace
{
    // Release でインライン展開されると、呼び出し履歴にこの関数の名前が出なくなるので、展開させない。
    __declspec(noinline) void AllocateTooMuch()
    {
        // 16 TiB。確保の上限の確認（不正な大きさ）には当たらず、実際の確保が失敗する大きさにする。
        constexpr uint64_t TOO_MANY_BYTES = 1ull << 44;
        void* memory = ::operator new(TOO_MANY_BYTES);
        ::operator delete(memory);
    }
}

TEST_CASE("child: allocation failure on a thread" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::StartThread("OutOfMemoryTest", [](std::stop_token) { AllocateTooMuch(); }).join();
}

TEST_CASE("an allocation failure is logged with the allocation site in the stack trace, then aborts")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: allocation failure on a thread");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("メモリの確保に失敗") != std::string::npos);
    CHECK(result.output.find("AllocateTooMuch") != std::string::npos);
    // operator new の中で呼ばれていれば、巻き戻す前の呼び出し履歴を取れている。
    CHECK(result.output.find("operator new") != std::string::npos);
}

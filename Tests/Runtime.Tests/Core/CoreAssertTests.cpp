#include <cstdint>
#include <source_location>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Core/Assert.h"

namespace
{
    struct RecordedFailure
    {
        std::string message;
        uint32_t line = 0;
    };

    std::vector<RecordedFailure> recorded_failures;

    void RecordFailure(std::string_view message, const std::source_location& location)
    {
        recorded_failures.push_back({std::string(message), location.line()});
    }

    // テストの間で、差し替えた処理が残らないようにする。
    class ScopedAssertionHandler
    {
      public:
        explicit ScopedAssertionHandler(SDEngine::AssertionHandler handler)
            : previous(SDEngine::SetAssertionHandler(handler))
        {
            recorded_failures.clear();
        }

        ~ScopedAssertionHandler()
        {
            SDEngine::SetAssertionHandler(this->previous);
        }

        ScopedAssertionHandler(const ScopedAssertionHandler&) = delete;
        ScopedAssertionHandler& operator=(const ScopedAssertionHandler&) = delete;

      private:
        SDEngine::AssertionHandler previous;
    };
}

TEST_CASE("Check reports a failure with the message and the caller's line")
{
    ScopedAssertionHandler handler(RecordFailure);

    const uint32_t expected_line = std::source_location::current().line() + 1;
    SDEngine::Check(false, "check message");

    REQUIRE(recorded_failures.size() == 1);
    CHECK(recorded_failures[0].message == "check message");
    CHECK(recorded_failures[0].line == expected_line);
}

TEST_CASE("Check does nothing when the condition holds")
{
    ScopedAssertionHandler handler(RecordFailure);

    SDEngine::Check(true, "never reported");

    CHECK(recorded_failures.empty());
}

TEST_CASE("Assert reports a failure only in Debug")
{
    ScopedAssertionHandler handler(RecordFailure);

    SDEngine::Assert(false, "assert message");

    CHECK(recorded_failures.size() == (SDEngine::IS_DEBUG ? 1u : 0u));
}

TEST_CASE("SetAssertionHandler returns the previous handler, and nullptr when the default was in use")
{
    const SDEngine::AssertionHandler before = SDEngine::SetAssertionHandler(RecordFailure);
    CHECK(before == nullptr);
    CHECK(SDEngine::SetAssertionHandler(nullptr) == RecordFailure);
    CHECK(SDEngine::SetAssertionHandler(nullptr) == nullptr);
}

// 既定の処理はプロセスを終えるので、子プロセスでだけ実行する（skip の印を付け、下のテストが --no-skip で呼ぶ）。
TEST_CASE("child: default assertion handler logs and aborts" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::Check(false, "子プロセスでの確認の失敗");
}

TEST_CASE("the default assertion handler logs the message, location and stack trace, then aborts")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: default assertion handler logs and aborts");

    INFO(result.output);
    // 子のテストケースが doctest の abort の扱いを既定に戻すので、エンジンの処理が std::abort() まで届けば 3 で終わる。
    // ダイアログが出ると 30 秒で止められ、-2 になる（D-ENG-48）。
    CHECK(result.exit_code == 3);
    // 呼び出し履歴の行には、モジュール名（Runtime_Tests!）が付く。見出しだけでなく中身があることを確かめる（D-ENG-34）。
    CHECK(result.output.find("Runtime_Tests!") != std::string::npos);
    CHECK(result.output.find("子プロセスでの確認の失敗") != std::string::npos);
    CHECK(result.output.find("CoreAssertTests.cpp") != std::string::npos);
    CHECK(result.output.find("呼び出し履歴") != std::string::npos);
}

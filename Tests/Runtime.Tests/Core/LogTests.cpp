#include <ostream>
#include <string>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Core/Log.h"

// 標準出力と標準エラーへの書き出しは、同じプロセスの中では取れないので、子プロセスで書かせて親で読む。
TEST_CASE("child: log writes one line per call with the level" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::LogInfo("info message 日本語");
    SDEngine::LogWarning("warning message");
    SDEngine::LogError("error message");
}

TEST_CASE("log writes info to stdout and warnings and errors to stderr, one line each")
{
    const auto result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: log writes one line per call with the level");
    REQUIRE(result.exit_code == 0);
    CHECK(result.output.find("[INFO] info message 日本語\n") != std::string::npos);
    CHECK(result.output.find("[WARN] warning message\n") != std::string::npos);
    CHECK(result.output.find("[ERROR] error message\n") != std::string::npos);
}

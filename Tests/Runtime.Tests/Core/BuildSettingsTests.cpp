#include <string>
#include <type_traits>

#include <doctest/doctest.h>
#include <windows.h>

#include "Common/ChildProcess.h"

// D-ENG-21: 文字列は UTF-8。exe は UTF-8 モードのマニフェストで動き、UNICODE は定義しない。
TEST_CASE("the process runs with the UTF-8 code page from the manifest")
{
    CHECK(GetACP() == CP_UTF8);
}

// UNICODE が定義されていなければ、Win32 のマクロは A 版（UTF-8）を選ぶ。型で決まるので、ビルドの時点で確かめる。
static_assert(std::is_same_v<TCHAR, char>, "UNICODE が定義されている（D-ENG-21）");

// D-ENG-43: コンソールの出力のコードページは UTF-8 モードでも変わらないので、exe の main の最初で UTF-8 にする。
TEST_CASE("the console output code page is UTF-8")
{
    CHECK(GetConsoleOutputCP() == CP_UTF8);
}

TEST_CASE("child: does nothing" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
}

// コンソールは、起動した cmd や PowerShell と共有している。exe が終わったら、出力のコードページを元に戻す（D-ENG-43）。
TEST_CASE("the exe restores the console output code page when it exits")
{
    const UINT before = GetConsoleOutputCP();
    REQUIRE_MESSAGE(before != 0, "コンソールが無いと確かめられない（RunTests.bat は cmd から実行する）");

    // 子が UTF-8 に変えたあと、元の値（ここでは 932）に戻すかを見る。
    constexpr UINT SHIFT_JIS = 932;
    SetConsoleOutputCP(SHIFT_JIS);
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: does nothing");
    const UINT after = GetConsoleOutputCP();
    SetConsoleOutputCP(before);

    INFO(result.output);
    CHECK(result.exit_code == 0);
    CHECK(after == SHIFT_JIS);
}

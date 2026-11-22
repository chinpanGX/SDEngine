#include <type_traits>

#include <doctest/doctest.h>
#include <windows.h>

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

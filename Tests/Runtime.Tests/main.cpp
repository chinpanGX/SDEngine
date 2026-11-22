#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>
#include <windows.h>

#include "Core/TerminateHandler.h"

int main(int argc, char** argv)
{
    // テストの exe でも、捕まえていない例外の内容をログに残す（D-ENG-24）。子プロセスのテストもこれを確かめる。
    SDEngine::InstallTerminateHandler();
    // UTF-8 モードでも、コンソールの出力のコードページは変わらない。
    // 日本語のログが化けないよう、UTF-8 にする（D-ENG-43）。
    SetConsoleOutputCP(CP_UTF8);

    doctest::Context context(argc, argv);
    return context.run();
}

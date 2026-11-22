#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>
#include <windows.h>
#include <objbase.h>

#include "Core/TerminateHandler.h"

int main(int argc, char** argv)
{
    // テストの exe でも、捕まえていない例外とメモリ不足の内容をログに残す（D-ENG-24、D-ENG-49）。
    // 子プロセスのテストもこれを確かめる。
    SDEngine::InstallTerminateHandler();
    SDEngine::InstallOutOfMemoryHandler();

    // UTF-8 モードでも、コンソールの出力のコードページは変わらない。
    // 日本語のログが化けないよう UTF-8 にし、終わるときに元へ戻す（D-ENG-43）。
    // コンソールは起動した cmd や PowerShell と共有しているため。
    const UINT original_console_code_page = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);

    // WIC を使うテスト（ImportTexture など）のため、COM(MTA) を終わりまで初期化しておく。
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    doctest::Context context(argc, argv);
    const int result = context.run();

    if (SUCCEEDED(com_result))
    {
        CoUninitialize();
    }

    SetConsoleOutputCP(original_console_code_page);
    return result;
}

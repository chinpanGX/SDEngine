#include <cstdio>

#include <windows.h>

#include "Core/Assert.h"
#include "Core/TerminateHandler.h"
#include "RenderPipeline/RenderPipeline.h"
#include "Scene/Scene.h"

int main()
{
    // 捕まえていない例外の内容をログに残す（D-ENG-24）。ほかの処理より先に登録する。
    SDEngine::InstallTerminateHandler();
    // UTF-8 モードでも、コンソールの出力のコードページは変わらない。
    // 日本語のログが化けないよう、UTF-8 にする（D-ENG-43）。
    SetConsoleOutputCP(CP_UTF8);

    // マニフェストが付いていないと、日本語のパスが OS の既定の文字コードで壊れる。
    // 気づかずに進まないよう、ここで止める（D-ENG-21）。
    SDEngine::Check(GetACP() == CP_UTF8, "UTF-8 モードで動いていない（Cpp.Utf8.manifest が埋め込まれていない）");

    // 土台の確認だけ。「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01）で、窓と D3D12 の初期化に置き換える。
    std::printf("Runtime.exe: %s, %s\n", SDEngine::Scene::LibraryName(), SDEngine::RenderPipeline::LibraryName());
    return 0;
}

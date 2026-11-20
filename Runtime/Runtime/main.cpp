#include <cstdio>

#include "RenderPipeline/RenderPipeline.h"
#include "Scene/Scene.h"

int main()
{
    // 土台の確認だけ。「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01）で、窓と D3D12 の初期化に置き換える。
    std::printf("Runtime.exe: %s, %s\n", SD::Scene::LibraryName(), SD::RenderPipeline::LibraryName());
    return 0;
}

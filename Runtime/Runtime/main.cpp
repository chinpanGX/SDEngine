#include <cstdio>

#include "RenderPipeline/RenderPipeline.h"
#include "Scene/Scene.h"

int main()
{
    // 土台の確認だけ。M0 で、窓と D3D12 の初期化に置き換える。
    std::printf("Runtime.exe: %s, %s\n", SD::Scene::LibraryName(), SD::RenderPipeline::LibraryName());
    return 0;
}

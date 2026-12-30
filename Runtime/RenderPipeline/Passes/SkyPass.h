#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // 大気 LUT と環境光（キューブ、SH9、プリフィルタ、DFG）を、パラメータが変わったときだけ作り直す。
    // AddDeferredLightingPass と AddTransparentPass より前に呼ぶ。
    void AddEnvironmentPass(RenderGraph::RenderGraph& graph, DeferredPassData& data);

    // 空のパス。AddDeferredLightingPass のあと、AddTransparentPass の前に呼ぶ。大気のパラメータ
    // 深度 0 の画素へ Sky-View の放射輝度と太陽円盤を Scene Color へ書く。LUT の作り直しは AddEnvironmentPass の仕事。
    // data.fill_background が true なら、空の代わりに data.background_color を、同じ画素へ書く。露出は掛けない。
    void AddSkyPass(RenderGraph::RenderGraph& graph, DeferredPassData& data);
}

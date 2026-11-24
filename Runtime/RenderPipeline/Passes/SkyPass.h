#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // 空のパス（FR-RND-05）。AddDeferredLightingPass のあと、AddTransparentPass の前に呼ぶ。大気のパラメータ
    // （data.atmosphere_params）が前のフレームから変わっていれば、3 つの LUT を作り直し、深度 0 の画素へ
    // Sky-View の放射輝度と太陽円盤を Scene Color へ書く。
    void AddSkyPass(RenderGraph::RenderGraph& graph, DeferredPassData& data);
}

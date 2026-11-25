#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // MToon のアウトライン（FR-TOON-04。パス 10）。data.toon_outline_draws の裏面を法線方向へ膨らませ、Scene Color、
    // 深度、モーションベクトルへ書く。Toon Forward のあと、Transparent の前に呼ぶ。toon_outline_draws
    // が空なら描かない。
    void AddToonOutlinePass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data);
}

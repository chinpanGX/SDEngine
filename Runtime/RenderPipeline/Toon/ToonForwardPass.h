#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // MToon の Forward+ パス（FR-TOON-02）。data.toon_draws を、クラスタのライトリストと影を使って Scene Color に
    // 描き、深度に書く。Deferred Lighting のあと、Transparent の前に呼ぶ。toon_draws が空なら、何も描かない。
    void AddToonForwardPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data);
}

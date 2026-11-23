#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // パス 8: Deferred Lighting（D-RND-01）。フルスクリーンで GBuffer を読み、Scene Color（R16G16B16A16_FLOAT）に
    // 書く。Scene Color は一時リソースで、data.scene_color に入れる。AddGBufferPass のあとに呼ぶ。
    void AddDeferredLightingPass(RenderGraph::RenderGraph& graph, DeferredPassData& data);
}

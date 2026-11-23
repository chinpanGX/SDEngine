#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // パス 2: GBuffer（D-RND-01）。Lit マテリアルを GBuffer0〜3 に書き、Motion Vectors も出す。深度は Depth Prepass の
    // 値と EQUAL で比べ、書かない。作った GBufferTargets は data.targets に入れる。
    void AddGBufferPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data);
}

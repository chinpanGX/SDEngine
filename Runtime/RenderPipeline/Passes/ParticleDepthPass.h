#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // 不透明の深度を、粒のシェーダが読む一時のテクスチャに写す。AddTransparentPass の前に呼ぶ。
    // Transparent のパスは深度を書き込みの状態で結ぶので、同じものを読めないため。
    void AddParticleDepthPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth,
                              DeferredPassData& data);
}

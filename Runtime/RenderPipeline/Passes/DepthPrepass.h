#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // パス 1: Depth Prepass。不透明のメッシュの深度だけを書く（トゥーンの物体も入れる）。
    // 深度は 0、ステンシルは 0 でクリアする。メッシュが無くても、クリアはする。
    void AddDepthPrepass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth,
                         const DeferredPassData& data);
}

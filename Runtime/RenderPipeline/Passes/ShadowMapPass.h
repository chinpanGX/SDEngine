#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // 影の深度を描く（FR-RND-04）。Directional のカスケードごとのスライスと、Point と Spot
    // のアトラスのタイルに、不透明の 描画項目（data.draws）の深度だけを書く。終わったら、2
    // つのテクスチャをシェーダから読める状態にする。影を描く
    // ライトが無くても、テクスチャはクリアして読める状態にする。Deferred Lighting の前に呼ぶ。
    void AddShadowMapPass(RenderGraph::RenderGraph& graph, DeferredPassData& data);
}

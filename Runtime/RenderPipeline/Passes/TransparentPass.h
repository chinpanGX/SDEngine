#pragma once

#include <span>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // 透明の描画項目を、sort_distance の大きい順（奥から手前）に並べる。同じ距離は登録の順（order）を保つ。
    // 並べ替えは、その場で行い、確保しない（毎フレームの確保をしない。D-ENG-37）。
    void SortTransparentBackToFront(std::span<TransparentDrawItem> items);

    // パス 13: Transparent（D-RND-01、D-RND-04）。Surface Type が Transparent の描画項目を、Forward+（クラスタの
    // ライトリスト）、Premultiplied Alpha で Scene Color に描く。深度は読み、書かない。Deferred Lighting のあと、
    // Tonemap の前に呼ぶ。data.transparent_draws が空のときは、何も描かない（呼び出し側は、空なら登録しなくてよい）。
    void AddTransparentPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data);
}

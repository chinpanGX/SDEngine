#pragma once

#include <span>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    struct UiWorldCanvasItem;

    // World Space の Canvas 1 枚を、並べるための値だけを入れた描画項目にする。ui_canvas は
    // UiRenderer::DrawWorldCanvas に渡す番号。距離は、camera_position から Canvas の中心までの直線の長さ
    // （メッシュ、粒と同じ測り方）。order は、同じ距離のときの順。
    [[nodiscard]] TransparentDrawItem MakeUiCanvasDrawItem(const UiWorldCanvasItem& canvas, uint32_t ui_canvas,
                                                           const Float3& camera_position, uint32_t order) noexcept;

    // 透明の描画項目を、描く順に並べる。鍵は、sorting_order の小さい順、queue_offset の小さい順、
    // sort_distance の大きい順（奥から手前）、登録の順（order）。
    // 並べ替えは、その場で行い、確保しない（毎フレームの確保をしない）。
    void SortTransparentBackToFront(std::span<TransparentDrawItem> items);

    // パス 13: Transparent。Surface Type が Transparent の描画項目を、Forward+（クラスタの
    // ライトリスト）、Premultiplied Alpha で Scene Color に描く。深度は読み、書かない。Deferred Lighting のあと、
    // Tonemap の前に呼ぶ。data.transparent_draws が空のときは、何も描かない（呼び出し側は、空なら登録しなくてよい）。
    void AddTransparentPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data);
}

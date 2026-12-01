#pragma once

#include "RenderGraph/RenderGraph.h"

namespace SDEngine::RenderPipeline
{
    struct DeferredPassData;
    struct PostProcessViewState;

    // Post / TAA パネルの確認表示のパス。どれもポストプロセス（Final）のあとに、出力の矩形へ書く。

    // Motion Vectors を、向きを色相、長さを明るさで出す（出力を上書きする）。
    void AddMotionVectorDebugPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                  DeferredPassData& data, PostProcessViewState& post);

    // TAA の履歴をクリップで棄却した割合をヒートマップで出す（出力を上書きする）。TAA を掛けていないフレームは黒。
    void AddTaaHistoryRejectionDebugPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                         DeferredPassData& data, PostProcessViewState& post);

    // 露出のヒストグラムを、出力の下の帯に半透明で重ねる。
    void AddExposureHistogramDebugPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                       DeferredPassData& data, PostProcessViewState& post);

    // 露出のヒストグラムを重ねるか。パネルで有効にし、かつビューが重ねてよい種類（Scene View とヘッドレス）のとき。
    [[nodiscard]] constexpr bool ShouldOverlayExposureHistogram(bool panel_enabled, bool view_allows_overlay) noexcept
    {
        return panel_enabled && view_allows_overlay;
    }
}

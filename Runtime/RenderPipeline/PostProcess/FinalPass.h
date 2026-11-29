#pragma once

#include "RenderGraph/RenderGraph.h"

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;
    struct RenderView;

    // Final のあとに足す処理（FR-RND-10）。
    struct FinalPassFeatures
    {
        // FXAA のパスを Final のあとに足すか。
        bool fxaa = false;
    };

    // ビューの設定から、Final のあとに足す処理を選ぶ。FXAA は、Anti-aliasing が FXAA で、ポストを飛ばさないときだけ。
    FinalPassFeatures SelectFinalPassFeatures(const RenderView& view);

    // Final のパスを足す。state.final_input（Color Lookup があればその出力、無ければ Uber
    // の出力）を読み、output（Rgba8Unorm か Rgba8UnormSrgb）に書く。state の値（定数、大きさ）は、呼ぶ前に入れておく。
    // state.fxaa のときは、Final は中間のテクスチャに書き、FXAA のパスがそれを読んで output に書く。
    void AddFinalPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state, RenderGraph::TextureHandle output);
}

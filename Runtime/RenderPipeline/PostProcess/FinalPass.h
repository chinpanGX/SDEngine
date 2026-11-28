#pragma once

#include "RenderGraph/RenderGraph.h"

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;

    // Final のパスを足す（FR-PP-01、FR-PP-02）。state.final_input（Color Lookup があればその出力、無ければ Uber
    // の出力）を読み、output（Rgba8Unorm か Rgba8UnormSrgb）に書く。state の値（定数、大きさ）は、呼ぶ前に入れておく。
    void AddFinalPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state, RenderGraph::TextureHandle output);
}

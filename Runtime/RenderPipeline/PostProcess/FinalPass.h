#pragma once

#include "RenderGraph/RenderGraph.h"

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;
    struct RenderView;

    // Final のあとに足す処理。
    struct FinalPassFeatures
    {
        // FXAA のパスを Final のあとに足すか。
        bool fxaa = false;
        // UI を重ねるか。真なら、Final は中間のテクスチャで止め、UI を重ねてから出力へ書く。
        bool ui = false;
    };

    // ビューの設定から、Final のあとに足す処理を選ぶ。FXAA は、Anti-aliasing が FXAA で、ポストを飛ばさないときだけ。
    FinalPassFeatures SelectFinalPassFeatures(const RenderView& view);

    // Final のパスを足す。state.final_input（Color Lookup があればその出力、無ければ Uber
    // の出力）を読み、output（Rgba8Unorm か Rgba8UnormSrgb）に書く。state の値（定数、大きさ）は、呼ぶ前に入れておく。
    // state.fxaa のときは、Final は中間のテクスチャに書き、FXAA のパスがそれを読んで output に書く。
    void AddFinalPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state, RenderGraph::TextureHandle output);

    // UI を重ねるときの Final。出力へは書かず、描く大きさの中間のテクスチャ（UI Target。Rgba16Float、リニア）に
    // 等倍で書いて、そのハンドルを返す。state.fxaa のときは、FXAA もここで済ませる。
    [[nodiscard]] RenderGraph::TextureHandle AddFinalPassToUiTarget(RenderGraph::RenderGraph& graph,
                                                                    PostProcessViewState& state);
    // ui_target を、出力の範囲へ伸縮して、出力の形式に合う符号化をして output に書く。
    void AddUiOutputPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state,
                         RenderGraph::TextureHandle ui_target, RenderGraph::TextureHandle output);
}

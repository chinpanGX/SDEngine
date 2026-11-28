#pragma once

#include "RenderGraph/RenderGraph.h"

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;

    // Uber の出力の形式。Color Lookup も、この形式で受け渡す。
    inline constexpr RenderHardwareInterface::Format UBER_OUTPUT_FORMAT = RenderHardwareInterface::Format::Rgba16Float;

    // Uber のパスを足す（FR-PP-01、FR-PP-02）。scene_color（HDR）と Bloom、LUT を読み、state.uber_output を作って書く。
    // state.final_input も、この出力にする。state の値（定数、大きさ、Bloom の計画）は、呼ぶ前に入れておく。
    void AddUberPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state,
                     RenderGraph::TextureHandle scene_color);
}

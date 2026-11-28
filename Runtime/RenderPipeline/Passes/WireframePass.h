#pragma once

#include <array>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // Wireframe の背景色（FR-SV-08）。作業の計画の決めたことは Scene View のクリア色（黒）だが、線も黒なので
    // 黒背景では線が見えない。そのため灰色にした（D-PH-41 の自己解決）。
    inline constexpr std::array<float, 4> WIREFRAME_BACKGROUND = {0.5f, 0.5f, 0.5f, 1.0f};

    // 三角形の辺を黒で output に描く（PSO の塗りつぶしを線にする）。clear が true のときは、先に output を
    // WIREFRAME_BACKGROUND で塗る（Wireframe）。false のときは、output の今の絵に重ねる（Shaded Wireframe。
    // AddPostProcessPasses のあとに呼ぶ）。
    void AddWireframePass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output, bool clear,
                          const DeferredPassData& data);
}

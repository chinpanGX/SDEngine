#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // パス表（D-RND-01）の 15「Post Process」の位置に置く暫定のパス（FR-RND-02）。Scene Color（HDR）に固定露出
    // （data.exposure）を掛け、PBR Neutral で 0〜1 に変換して、output（Rgba8Unorm か Rgba8UnormSrgb）へ書く。
    // FR-PP-01 の Tonemapping ができたら置き換える（D-PP-06）。AddDeferredLightingPass のあとに呼ぶ。
    void AddTonemapPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                        const DeferredPassData& data);
}

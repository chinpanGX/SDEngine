#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // パス 8: Deferred Lighting（D-RND-01）。フルスクリーンで GBuffer を読み、Scene Color（R16G16B16A16_FLOAT）に
    // 書く。Scene Color は一時リソースで、data.scene_color に入れる。AddGBufferPass のあとに呼ぶ。
    void AddDeferredLightingPass(RenderGraph::RenderGraph& graph, DeferredPassData& data);

    // 仮の出力のパス（決めたこと 6。FR-RND-02 で Tonemap のパスに置き換える）。Scene Color を 0〜1 に切って、
    // output（Rgba8Unorm か Rgba8UnormSrgb）へ書く。
    void AddTemporaryOutputCopyPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                    const DeferredPassData& data);
}

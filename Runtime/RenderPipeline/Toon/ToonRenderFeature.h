#pragma once

#include <string_view>

#include "RenderGraph/RenderGraphResources.h"

namespace SDEngine::RenderGraph
{
    class RenderGraph;
}

namespace SDEngine::RenderPipeline
{
    struct DeferredPassData;

    // MToon を描く Renderer Feature（FR-TOON-03）。Toon Forward（パス 9）を足す。Transparent（パス 13）と
    // Depth Prepass の MToon の分は、DeferredRenderer が持つ描画項目から、既存のパスが描く。
    // AutoRegistry<RenderFeatureEntry> に自己登録する（ToonRenderFeature.cpp）。
    class ToonRenderFeature
    {
      public:
        static constexpr std::string_view NAME = "Toon (MToon)";

        static void AddPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth,
                              DeferredPassData& data);
    };
}

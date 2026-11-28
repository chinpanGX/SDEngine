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

    // Surface Cache GI の Renderer Feature（FR-GI-03。D-GI-05）。ON / OFF だけで、設定は Volume の
    // SurfaceCacheGlobalIllumination が持つ。DeferredPassData に SurfaceCache の入力（surface_cache）が
    // 入っているフレームだけ、Allocate / Schedule / Trace / Evict の 4 パスを足す。
    // AutoRegistry<RenderFeatureEntry> に自己登録する（SurfaceCacheFeature.cpp）。
    class SurfaceCacheGIFeature
    {
      public:
        static constexpr std::string_view NAME = "Surface Cache GI";

        static void AddPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth,
                              DeferredPassData& data);
    };
}

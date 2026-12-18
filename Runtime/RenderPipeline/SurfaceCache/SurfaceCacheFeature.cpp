#include "pch.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheFeature.h"

#include "Core/AutoRegistry.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/RenderFeature.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        SDENGINE_AUTO_REGISTER(RenderFeatureEntry, SurfaceCacheGIFeature,
                               {.name = SurfaceCacheGIFeature::NAME, .add_passes = &SurfaceCacheGIFeature::AddPasses});
    }

    void SurfaceCacheGIFeature::AddPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle /*depth*/,
                                          DeferredPassData& data)
    {
        // キャッシュを持つ側（RaytracingScene を持つレンダラ）が data.surface_cache を入れたフレームだけ、4
        // つのパスを足す。
        if (data.surface_cache != nullptr && data.surface_cache_resources != nullptr)
        {
            data.surface_cache->AddPasses(graph, *data.surface_cache_resources);
        }
    }
}

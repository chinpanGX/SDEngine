#include "pch.h"

#include "RenderPipeline/Toon/ToonRenderFeature.h"

#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/RenderFeatureRegistry.h"
#include "RenderPipeline/Toon/ToonForwardPass.h"

namespace SDEngine::RenderPipeline
{
    void ToonRenderFeature::AddPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth,
                                      DeferredPassData& data)
    {
        if (!data.toon_draws.empty())
        {
            AddToonForwardPass(graph, depth, data);
        }
    }

    namespace
    {
        // 自己登録。DeferredRenderer が AddPasses を参照するので、この翻訳単位はリンクから落ちない。
        [[maybe_unused]] const bool REGISTERED = [] {
            RenderFeatureRegistry::Register({ToonRenderFeature::NAME, &ToonRenderFeature::AddPasses});
            return true;
        }();
    }
}

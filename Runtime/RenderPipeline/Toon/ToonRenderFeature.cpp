#include "pch.h"

#include "RenderPipeline/Toon/ToonRenderFeature.h"

#include "Core/AutoRegistry.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/RenderFeature.h"
#include "RenderPipeline/Toon/ToonDebugView.h"
#include "RenderPipeline/Toon/ToonForwardPass.h"
#include "RenderPipeline/Toon/ToonOutlinePass.h"

namespace SDEngine::RenderPipeline
{
    void ToonRenderFeature::AddPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth,
                                      DeferredPassData& data)
    {
        if (!data.toon_draws.empty())
        {
            // OutlineOnly は本体を描かず、アウトラインだけ（FR-DBG-09。Depth Prepass は Toon を含んだまま）。
            if (GetToonDebugSettings().view != ToonDebugViewMode::OutlineOnly)
            {
                AddToonForwardPass(graph, depth, data);
            }
            if (!data.toon_outline_draws.empty())
            {
                AddToonOutlinePass(graph, depth, data);
            }
        }
    }

    namespace
    {
        // 自己登録。RenderPipeline.lib は /WHOLEARCHIVE で残す（D-PH-15）。
        SDENGINE_AUTO_REGISTER(RenderFeatureEntry, ToonRenderFeature,
                               {.name = ToonRenderFeature::NAME, .add_passes = &ToonRenderFeature::AddPasses});
    }
}

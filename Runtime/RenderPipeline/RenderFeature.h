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

    // Renderer Features の 1 件（FR-TOON-03）。Core/AutoRegistry.h の AutoRegistry<RenderFeatureEntry> に
    // SDENGINE_AUTO_REGISTER で自己登録する（D-ENV-09）。name が Renderer Features の一覧に出る名前で、
    // add_passes は Render のとき、Deferred Lighting のあとに名前の順で呼ばれる（D-RG-05）。
    // shortcut: 順序の指定、有効と無効の切り替え、設定の持ち方はまだ無い。Feature が増えるときに足す。
    struct RenderFeatureEntry
    {
        std::string_view name;
        void (*add_passes)(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data);
    };
}

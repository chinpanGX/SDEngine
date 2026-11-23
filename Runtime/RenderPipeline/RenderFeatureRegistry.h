#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "RenderGraph/RenderGraphResources.h"

namespace SDEngine::RenderGraph
{
    class RenderGraph;
}

namespace SDEngine::RenderPipeline
{
    struct DeferredPassData;

    // Renderer Features の最小の登録口（FR-TOON-03）。Feature は、静的なオブジェクトで自己登録する。
    // 表示名が Renderer Features の一覧に出る名前で、add_passes が Render のとき、Deferred Lighting のあとに呼ばれる。
    // shortcut: 順序の指定、有効と無効の切り替え、設定の持ち方はまだ無い。Feature が増えるときに足す。
    struct RenderFeatureEntry
    {
        std::string_view name;
        void (*add_passes)(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, DeferredPassData& data);
    };

    class RenderFeatureRegistry
    {
      public:
        static void Register(const RenderFeatureEntry& entry)
        {
            Storage().push_back(entry);
        }

        [[nodiscard]] static std::span<const RenderFeatureEntry> Entries() noexcept
        {
            return Storage();
        }

      private:
        static std::vector<RenderFeatureEntry>& Storage()
        {
            static std::vector<RenderFeatureEntry> entries;
            return entries;
        }
    };
}

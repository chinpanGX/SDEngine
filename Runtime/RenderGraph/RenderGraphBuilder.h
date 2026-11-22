#pragma once

#include <string_view>

#include "RenderGraph/RenderGraphResources.h"

namespace SDEngine::RenderGraph
{
    class RenderGraph;
    struct RenderPass;

    // setup に渡す。パスが作る、読む、書くリソースを宣言する。
    class RenderGraphBuilder
    {
      public:
        RenderGraphBuilder(RenderGraph& graph_in, RenderPass& pass_in) noexcept;

        // 名前は、使い回すリソースの枠の std::string に assign する（D-ENG-69。パスの名前と同じ理由）。
        [[nodiscard]] TextureHandle Create(std::string_view name, const TextureDesc& desc);
        void Read(TextureHandle handle);
        void Write(TextureHandle handle);
        // false にすると、出力を持たないパス（読み戻しなど）をカリングしない（FR-RG-03）。
        void AllowPassCulling(bool allow) noexcept;

      private:
        RenderGraph& graph;
        RenderPass& pass;
    };
}

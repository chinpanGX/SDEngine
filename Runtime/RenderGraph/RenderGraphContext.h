#pragma once

#include <cstdint>

#include "RenderGraph/RenderGraphResources.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class Texture;
}

namespace SDEngine::RenderGraph
{
    class RenderGraph;

    // execute に渡す。RenderGraph::Execute が、実行のあいだだけ作る。
    class RenderGraphContext
    {
      public:
        static constexpr uint32_t NO_SRV_INDEX = 0xFFFFFFFFu;

        // graph の resolved_textures と resolved_srv_indices を、リソースの番号で引く。取り込んだリソースの SRV
        // の番号は NO_SRV_INDEX（実物の Texture が持つ SRV を使う）。
        RenderGraphContext(RenderHardwareInterface::CommandList& commands_in, const RenderGraph& graph_in) noexcept;

        [[nodiscard]] RenderHardwareInterface::CommandList& GetCommandList() const noexcept;
        [[nodiscard]] RenderHardwareInterface::Texture& GetTexture(TextureHandle handle) const;
        [[nodiscard]] RenderHardwareInterface::DescriptorIndex GetSrvIndex(TextureHandle handle) const;

      private:
        RenderHardwareInterface::CommandList& commands;
        const RenderGraph& graph;
    };
}

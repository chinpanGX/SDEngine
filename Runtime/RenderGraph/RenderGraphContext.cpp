#include "pch.h"

#include "RenderGraph/RenderGraphContext.h"

#include "Core/Assert.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderGraph
{
    RenderGraphContext::RenderGraphContext(RenderHardwareInterface::CommandList& commands_in,
                                           const RenderGraph& graph_in) noexcept
        : commands(commands_in), graph(graph_in)
    {
    }

    RenderHardwareInterface::CommandList& RenderGraphContext::GetCommandList() const noexcept
    {
        return this->commands;
    }

    RenderHardwareInterface::Texture& RenderGraphContext::GetTexture(TextureHandle handle) const
    {
        Check(handle.IsValid() && handle.index < this->graph.resolved_textures.size(),
              "グラフに無いリソースのハンドルを使った");
        return *this->graph.resolved_textures[handle.index];
    }

    RenderHardwareInterface::DescriptorIndex RenderGraphContext::GetSrvIndex(TextureHandle handle) const
    {
        Check(handle.IsValid() && handle.index < this->graph.resolved_srv_indices.size(),
              "グラフに無いリソースのハンドルを使った");
        const uint32_t index = this->graph.resolved_srv_indices[handle.index];
        if (index != NO_SRV_INDEX)
        {
            return index;
        }
        return this->graph.resolved_textures[handle.index]->GetSrvIndex();
    }
}

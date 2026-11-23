#pragma once

#include <memory>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::App
{
    void DeclareFrameStructure(RenderGraph::RenderGraph& graph, const RenderHardwareInterface::Texture& back_buffer,
                               bool with_picking);
    Result<void> EnsureDepthSize(RenderHardwareInterface::Device& device,
                                 RenderHardwareInterface::FrameResources& frames,
                                 std::unique_ptr<RenderHardwareInterface::Texture>& depth,
                                 const RenderHardwareInterface::Texture& back_buffer);
} // namespace SDEngine::App

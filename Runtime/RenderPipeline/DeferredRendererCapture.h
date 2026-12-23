#pragma once

#include <memory>

#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/DeferredRenderer.h"

namespace SDEngine::RenderPipeline
{
    // Reflection Probe の撮影が使うグラフと描画先。DeferredRenderer のコンストラクタとデストラクタ、
    // CaptureReflectionProbes のファイルだけが include する。
    struct DeferredRenderer::CaptureState
    {
        RenderGraph::RenderGraph graph;
        std::unique_ptr<RenderGraph::TransientResourcePool> pool;
        std::unique_ptr<RenderGraph::GpuTimer> timer;
        RenderHardwareInterface::GpuMarkers markers;
        std::unique_ptr<RenderHardwareInterface::Texture> depth;
        std::unique_ptr<RenderHardwareInterface::Texture> output;
    };
}

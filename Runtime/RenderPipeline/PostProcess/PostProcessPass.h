#pragma once

#include <cstdint>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"

namespace SDEngine::RenderPipeline
{
    class VolumeStack;

    // PP のパスを D-PP-01 の順に足す: Exposure、Bloom、LUT の焼き、Uber、Color Lookup、Final。
    // LUT の焼きのパスは、VolumeStack のハッシュが変わったフレームだけ足す（D-PP-02。AddColorGradingLutPass）。
    // scene_color は HDR の Scene Color、output は Rgba8Unorm か Rgba8UnormSrgb。
    void AddPostProcessPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState& state,
                              uint32_t width, uint32_t height, float camera_ev100, bool dither,
                              RenderGraph::TextureHandle scene_color, RenderGraph::TextureHandle output);
}

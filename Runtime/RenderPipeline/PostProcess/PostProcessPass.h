#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"

namespace SDEngine::RenderPipeline
{
    class VolumeStack;

    // PP のパスを URP の順に足す: Exposure、Bloom、LUT の焼き、Uber、Color Lookup、Final。
    // LUT の焼きのパスは、VolumeStack のハッシュが変わったフレームだけ足す（AddColorGradingLutPass）。
    // scene_color は HDR の Scene Color、output は Rgba8Unorm か Rgba8UnormSrgb。
    void AddPostProcessPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState& state,
                              uint32_t width, uint32_t height, float camera_ev100, bool dither,
                              RenderGraph::TextureHandle scene_color, RenderGraph::TextureHandle output);

    namespace PostProcessPass
    {
        // 効果を掛ける順（LUT の中の順を含む）。名前は Volume のオーバーライドの型名か、「型名.フィールド名」。
        // Volume のオーバーライドでない手順（Exposure の計測、TAA、Dither、出力の符号化）は含めない。
        [[nodiscard]] std::vector<std::string> GetExecutionOrder();
    }
}

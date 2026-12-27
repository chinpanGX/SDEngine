#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"

namespace SDEngine::RenderPipeline
{
    class VolumeStack;

    // PP のパスを URP の順に足す: Exposure、Bloom、LUT の焼き、Uber、Color Lookup。
    // LUT の焼きのパスは、VolumeStack のハッシュが変わったフレームだけ足す（AddColorGradingLutPass）。
    // scene_color は HDR の Scene Color。Final は足さない。UI を重ねるかで形が変わるので、呼ぶ側が
    // state.final_input を読む Final（FinalPass.h）を足す。
    void AddPostProcessPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState& state,
                              uint32_t width, uint32_t height, float camera_ev100, bool dither,
                              RenderGraph::TextureHandle scene_color);

    // HDR 出力の基準白と範囲（Tonemapping の paper_white、min_nits、max_nits）を constants に入れる。
    void FillOutputConstants(const VolumeStack& stack, FinalConstants& constants);

    namespace PostProcessPass
    {
        // 効果を掛ける順（LUT の中の順を含む）。名前は Volume のオーバーライドの型名か、「型名.フィールド名」。
        // Volume のオーバーライドでない手順（Exposure の計測、TAA、Dither、出力の符号化）は含めない。
        [[nodiscard]] std::vector<std::string> GetExecutionOrder();
    }
}

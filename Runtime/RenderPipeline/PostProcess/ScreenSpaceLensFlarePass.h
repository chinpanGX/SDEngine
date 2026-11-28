#pragma once

#include <filesystem>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    // ScreenSpaceLensFlare.hlsl の PSO（ストリークの 3 つ、重ね合わせ、Bloom への足し込み）を作って state に入れる。
    [[nodiscard]] Result<void> CreateScreenSpaceLensFlarePipelines(RenderHardwareInterface::Device& device,
                                                                   const RenderHardwareInterface::RootSignature& root,
                                                                   RenderHardwareInterface::ShaderCompiler& compiler,
                                                                   const std::filesystem::path& shader_directory,
                                                                   PostProcessViewState& state);

    // Screen Space Lens Flare（FR-PP-06）。Bloom のあと、Uber の前に足す（D-PP-01 の順）。
    // Bloom の段からフレアを作り、Bloom の結果に足したテクスチャを state.bloom_result にする（Uber は Bloom
    // として読む）。 state.lens_flare_plan が効いていないか、Bloom の段が無ければ、何も足さない。
    void AddScreenSpaceLensFlarePass(RenderGraph::RenderGraph& graph, const VolumeStack& stack,
                                     PostProcessViewState& state);
}

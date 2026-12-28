#pragma once

#include <filesystem>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;

    // Bloom の 3 つの PSO（Prefilter、Downsample、Upsample）を state に作る。
    [[nodiscard]] Result<void> CreateBloomPipelines(RenderHardwareInterface::Device& device,
                                                    const RenderHardwareInterface::RootSignature& root,
                                                    RenderHardwareInterface::ShaderCompiler& compiler,
                                                    const std::filesystem::path& shader_directory,
                                                    PostProcessViewState& state);

    // Bloom が有効なら、Prefilter、Downsample の連鎖、Upsample の連鎖のパスを足し、state.bloom_result に
    // 結果を入れる。Uber が結果を読んで合成するので、Uber の前に呼ぶ。Bloom が無効でも、Screen Space Lens Flare が
    // 効くなら足す。どちらも無効なら何も足さない（state.bloom_plan.levels は 0）。
    void AddBloomPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState& state,
                        RenderGraph::TextureHandle scene_color);
}

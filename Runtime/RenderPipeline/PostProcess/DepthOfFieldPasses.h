#pragma once

#include <filesystem>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    class VolumeStack;
    struct PostProcessViewState;

    // 被写界深度（Gaussian と Bokeh）の PSO を作って state に入れる。
    [[nodiscard]] Result<void> CreateDepthOfFieldPipelines(RenderHardwareInterface::Device& device,
                                                           const RenderHardwareInterface::RootSignature& root,
                                                           RenderHardwareInterface::ShaderCompiler& compiler,
                                                           const std::filesystem::path& shader_directory,
                                                           PostProcessViewState& state);

    // 被写界深度のパスを足し、出力を返す。効いていないか、深度（background_depth）が無ければ scene_color を返す。
    RenderGraph::TextureHandle AddDepthOfFieldPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack,
                                                     PostProcessViewState& state,
                                                     RenderGraph::TextureHandle scene_color);
}

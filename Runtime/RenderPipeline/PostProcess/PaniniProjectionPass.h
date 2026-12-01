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

    // パニーニ投影の PSO を作って state に入れる。
    [[nodiscard]] Result<void> CreatePaniniProjectionPipeline(RenderHardwareInterface::Device& device,
                                                              const RenderHardwareInterface::RootSignature& root,
                                                              RenderHardwareInterface::ShaderCompiler& compiler,
                                                              const std::filesystem::path& shader_directory,
                                                              PostProcessViewState& state);

    // パニーニ投影のパスを足し、出力を返す。効いていなければ scene_color を返す。
    RenderGraph::TextureHandle AddPaniniProjectionPass(RenderGraph::RenderGraph& graph, const VolumeStack& stack,
                                                       PostProcessViewState& state,
                                                       RenderGraph::TextureHandle scene_color);
}

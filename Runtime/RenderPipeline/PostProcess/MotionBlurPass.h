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

    // モーションブラーの PSO を作って state に入れる。
    [[nodiscard]] Result<void> CreateMotionBlurPipeline(RenderHardwareInterface::Device& device,
                                                        const RenderHardwareInterface::RootSignature& root,
                                                        RenderHardwareInterface::ShaderCompiler& compiler,
                                                        const std::filesystem::path& shader_directory,
                                                        PostProcessViewState& state);

    // モーションブラーのパスを足し、出力を返す。効いていないか、深度（background_depth）が無ければ scene_color を返す。
    // Camera And Objects は TAA の MV（taa_inputs.motion_vectors）を使い、無ければカメラの動きだけで掛ける。
    RenderGraph::TextureHandle AddMotionBlurPass(RenderGraph::RenderGraph& graph, const VolumeStack& stack,
                                                 PostProcessViewState& state, RenderGraph::TextureHandle scene_color);
}

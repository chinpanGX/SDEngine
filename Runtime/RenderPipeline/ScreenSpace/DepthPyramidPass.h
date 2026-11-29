#pragma once

#include <cstdint>
#include <filesystem>
#include <array>
#include <memory>
#include <span>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class GraphicsPipelineState;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    // 深度のピラミッド（HZB）の 1 段。
    struct DepthPyramidLevel
    {
        RenderGraph::TextureHandle texture;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // levels[0] は入力の深度そのもの。levels[i]（i >= 1）は levels[i - 1] の 2x2 の最大（Reverse-Z なので最も近い
    // 深度）で、大きさは前の段の半分の切り上げ。奇数の端の画素も、どこかの 2x2 に入る。最後の段は 1x1。
    // 段ごとに別の R32_FLOAT のテクスチャにする（Render Graph のテクスチャはミップを持たないため）。
    // 毎フレームのヒープ確保をしないように、段は固定の大きさの配列に置く（16 段で 32768 画素まで）。
    struct DepthPyramid
    {
        static constexpr uint32_t MAX_LEVELS = 16;

        std::array<DepthPyramidLevel, MAX_LEVELS> levels{};
        uint32_t level_count = 0;

        [[nodiscard]] std::span<const DepthPyramidLevel> GetLevels() const
        {
            return std::span<const DepthPyramidLevel>(this->levels).first(this->level_count);
        }
    };

    struct DepthPyramidResources
    {
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        const RenderHardwareInterface::GraphicsPipelineState* pipeline = nullptr;
    };

    // ScreenSpace/DepthPyramid.hlsl の PSO（R32_FLOAT に書く）を作る。
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> CreateDepthPyramidPipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);

    // SSAO か SSR のどちらかが効いているか（深度のピラミッドを作るか）。
    [[nodiscard]] bool NeedsDepthPyramid(const VolumeStack& stack);

    // depth（.r を深度として読む SRV）から、1x1 までの段を作るパスを足す。パスの名前は "Depth Pyramid <段>"。
    [[nodiscard]] DepthPyramid AddDepthPyramidPasses(RenderGraph::RenderGraph& graph,
                                                     const DepthPyramidResources& resources,
                                                     RenderGraph::TextureHandle depth, uint32_t width, uint32_t height);
}

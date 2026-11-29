#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"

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
    struct ContactShadows;

    struct ContactShadowsResources
    {
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        const RenderHardwareInterface::GraphicsPipelineState* pipeline = nullptr;
    };

    struct ContactShadowsInputs
    {
        uint32_t ring_index = 0;
        uint32_t frame_offset = 0;
        // 深度とステンシルのテクスチャ（フル解像度）。
        RenderGraph::TextureHandle depth;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // ScreenSpace/ContactShadows.hlsl の PSO（R32_FLOAT に書く）を作る。
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> CreateContactShadowsPipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);

    // 接触影のマスク（R32_FLOAT。1 が遮蔽なし、0 が影）を作るパス "Contact Shadows" を足す。resources はグラフを
    // 実行し終えるまで生かしておく（execute がポインタで読む）。settings が無効なときは呼ばない（パスを足さない）。
    [[nodiscard]] RenderGraph::TextureHandle AddContactShadowsPass(RenderGraph::RenderGraph& graph,
                                                                   const ContactShadowsResources& resources,
                                                                   const ContactShadowsInputs& inputs,
                                                                   const ContactShadows& settings);
}

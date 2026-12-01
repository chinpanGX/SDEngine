#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/ScreenSpace/DepthPyramidPass.h"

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
    struct ScreenSpaceAmbientOcclusion;

    struct GtaoResources
    {
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        const RenderHardwareInterface::GraphicsPipelineState* gtao = nullptr;
        const RenderHardwareInterface::GraphicsPipelineState* upsample = nullptr;
    };

    struct GtaoInputs
    {
        uint32_t ring_index = 0;
        uint32_t frame_offset = 0;
        // 深度とステンシルのテクスチャ（フル解像度）。
        RenderGraph::TextureHandle depth;
        // 深度のピラミッドの 1 段目（半解像度）。GTAO はこの解像度で計算する。
        DepthPyramidLevel half_depth;
        // 法線（Oct24）と滑らかさの GBuffer。
        RenderGraph::TextureHandle gbuffer2;
        uint32_t width = 0;
        uint32_t height = 0;
        // トゥーン（ステンシルの印のある画素）に AO を掛けるか。false ならトゥーンの画素は 1 にする。
        bool toon_receive = false;
    };

    // ScreenSpace/Gtao.hlsl と GtaoUpsample.hlsl の PSO（どちらも R32_FLOAT に書く）を作る。
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> CreateGtaoPipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> CreateGtaoUpsamplePipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);

    // 半解像度の GTAO と、深度を見てフル解像度へ戻すパスを足す。resources はグラフを実行し終えるまで生かしておく
    // （execute がポインタで読む）。返すのは、フル解像度の AO（R32_FLOAT。1 が遮蔽
    // なし）。パスの名前は "GTAO" と "GTAO Upsample"。
    [[nodiscard]] RenderGraph::TextureHandle AddGtaoPasses(RenderGraph::RenderGraph& graph,
                                                           const GtaoResources& resources, const GtaoInputs& inputs,
                                                           const ScreenSpaceAmbientOcclusion& settings);
}

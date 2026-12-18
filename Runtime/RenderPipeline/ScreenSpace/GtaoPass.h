#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/ScreenSpace/DepthPyramidPass.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class ComputePipelineState;
    class Device;
    class GraphicsPipelineState;
    class RootSignature;
    class ShaderCompiler;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    struct ScreenSpaceAmbientOcclusion;

    struct GtaoResources
    {
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        const RenderHardwareInterface::ComputePipelineState* gtao = nullptr;
        const RenderHardwareInterface::GraphicsPipelineState* upsample = nullptr;
        // 半解像度の AO の持続テクスチャを作るのに使う。
        RenderHardwareInterface::Device* device = nullptr;
        // 半解像度の AO（R32_FLOAT、UAV と SRV）。GTAO は async compute で UAV に書くので、RenderGraph の一時テクスチャ
        // （SRV だけ）でなく、持続テクスチャを取り込む。大きさが変われば作り直す。
        std::unique_ptr<RenderHardwareInterface::Texture> half_ao;
        // shortcut: 作り直した古いテクスチャは、GPU が読み終えたかを見ずに最後まで持つ（SurfaceCacheResolver と同じ）。
        // 大きさが頻繁に変わるようになったら、フレームの fence で返す。
        std::vector<std::unique_ptr<RenderHardwareInterface::Texture>> retired;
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

    // ScreenSpace/Gtao.hlsl（Compute）と GtaoUpsample.hlsl（R32_FLOAT に書く）の PSO を作る。
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::ComputePipelineState>> CreateGtaoPipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> CreateGtaoUpsamplePipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);

    // 半解像度の GTAO と、深度を見てフル解像度へ戻すパスを足す。resources はグラフを実行し終えるまで生かしておく
    // （execute がポインタで読む）。返すのは、フル解像度の AO（R32_FLOAT。1 が遮蔽
    // なし）。パスの名前は "GTAO"（compute のキュー）と "GTAO Upsample"。半解像度の AO を作れなければ、ログを出して
    // 無効なハンドルを返す（AO なし）。
    [[nodiscard]] RenderGraph::TextureHandle AddGtaoPasses(RenderGraph::RenderGraph& graph, GtaoResources& resources,
                                                           const GtaoInputs& inputs,
                                                           const ScreenSpaceAmbientOcclusion& settings);

    // AddGtaoPasses の 2 つのパスを、別々に足す。compute のキューの "GTAO" と、その結果を読む "GTAO Upsample" の
    // あいだに graphics のパスを足すと、2 つのキューの仕事が重なる（続けて足すと、graphics は GTAO の完了を待つだけに
    // なる）。AddGtaoComputePass は半解像度の AO を返す（作れなければ、ログを出して無効なハンドル）。
    // AddGtaoUpsamplePass には同じ resources と inputs を渡す。half_ao が無効なら、パスを足さずに無効なハンドルを返す。
    [[nodiscard]] RenderGraph::TextureHandle AddGtaoComputePass(RenderGraph::RenderGraph& graph,
                                                                GtaoResources& resources, const GtaoInputs& inputs,
                                                                const ScreenSpaceAmbientOcclusion& settings);
    [[nodiscard]] RenderGraph::TextureHandle AddGtaoUpsamplePass(RenderGraph::RenderGraph& graph,
                                                                 GtaoResources& resources, const GtaoInputs& inputs,
                                                                 RenderGraph::TextureHandle half_ao);
}

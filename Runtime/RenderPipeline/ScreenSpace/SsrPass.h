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
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    struct ScreenSpaceReflection;

    // トゥーンの画素は GBuffer に滑らかさを持たないので、SSR はこの値で反射を求める。
    inline constexpr float TOON_SCREEN_SPACE_SMOOTHNESS = 0.5f;
    // SSR のレイがたどる深度のピラミッドの段の数の上限（ルート定数に SRV を並べるため）。
    inline constexpr uint32_t SSR_MAX_PYRAMID_LEVELS = 5;

    struct SsrResources
    {
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        const RenderHardwareInterface::GraphicsPipelineState* trace = nullptr;
        const RenderHardwareInterface::GraphicsPipelineState* composite = nullptr;
        // AA が TAA でないフレームに、Scene Color を履歴へ写す（SsrHistoryCopy.hlsl）。
        const RenderHardwareInterface::GraphicsPipelineState* history_copy = nullptr;
    };

    struct SsrInputs
    {
        uint32_t ring_index = 0;
        uint32_t frame_offset = 0;
        // 深度とステンシル（フル解像度）。
        RenderGraph::TextureHandle depth;
        DepthPyramid pyramid;
        RenderGraph::TextureHandle gbuffer0;
        RenderGraph::TextureHandle gbuffer1;
        RenderGraph::TextureHandle gbuffer2;
        // 画面空間の AO（無ければ無効のハンドル）。Deferred Lighting の鏡面の環境光と同じ遮蔽を引くために読む。
        RenderGraph::TextureHandle ambient_occlusion;
        // 照明を足し終えた Scene Color。SSR の色を加算で合成する。
        RenderGraph::TextureHandle scene_color;
        // 前のフレームの色（プリエクスポージャ済み。アルファは書いたときの露出の係数）。
        RenderHardwareInterface::Texture* history = nullptr;
        // Deferred Lighting と同じ環境光の入力。
        uint32_t prefilter_index = 0;
        uint32_t dfg_index = 0;
        uint32_t probe_index = 0;
        float reflection_intensity = 1.0f;
        uint32_t width = 0;
        uint32_t height = 0;
        // トゥーン（ステンシルの印のある画素）に SSR を掛けるか。false ならトゥーンの画素の SSR は 0 にする。
        bool toon_receive = false;
    };

    // ScreenSpace/Ssr.hlsl（R16G16B16A16_FLOAT に書く）と SsrComposite.hlsl（Scene Color に加算する）の PSO を作る。
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> CreateSsrPipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> CreateSsrCompositePipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);
    // ScreenSpace/SsrHistoryCopy.hlsl（R16G16B16A16_FLOAT に書く）の PSO を作る。
    [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>> CreateSsrHistoryCopyPipeline(
        RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
        RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);

    // AA が TAA でないフレームは TAA が履歴を書かないので、Scene Color を target（履歴の書き込み側）へ写すパス
    // "SSR History Copy" を足す。アルファは TAA と同じく、書いたときの露出の係数。
    // 書き込み側と読み込み側の入れ替えは、呼ぶ側が行う。resources はグラフを実行し終えるまで生かしておく。
    void AddSsrHistoryCopyPass(RenderGraph::RenderGraph& graph, const SsrResources& resources,
                               RenderGraph::TextureHandle scene_color, RenderHardwareInterface::Texture& target,
                               uint32_t ring_index, uint32_t frame_offset);

    // 深度のピラミッドをたどって前のフレームの色を拾うパス "SSR"（出力 "SSR"。RGB が反射の色、A が確からしさ）と、
    // Scene Color に confidence x (SSR の色 - 鏡面の環境光) x DFG を足すパス "SSR Composite" を足す。
    // resources と inputs はグラフを実行し終えるまで生かしておく（execute がポインタで読む）。返すのは "SSR"。
    [[nodiscard]] RenderGraph::TextureHandle AddSsrPasses(RenderGraph::RenderGraph& graph,
                                                          const SsrResources& resources, const SsrInputs& inputs,
                                                          const ScreenSpaceReflection& settings);
}

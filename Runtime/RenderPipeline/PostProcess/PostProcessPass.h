#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/PostProcess/ColorGradingLut.h"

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
    class VolumeStack;

    // PP パイプライン（FR-PP-01）のビューごとの状態。LUT と Uber、Final の PSO を持ち、フレームをまたぐ。
    // 毎フレーム書き換える値（パラメータ、大きさ、露出）もここに置き、パスの execute からはこのポインタ 1 つで読む（64
    // バイトの制限）。
    struct PostProcessViewState
    {
        [[nodiscard]] static Result<std::unique_ptr<PostProcessViewState>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_directory, RenderHardwareInterface::Format output_format);

        ~PostProcessViewState();

        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        std::unique_ptr<ColorGradingLut> lut;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> uber;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> final_pass;

        // Render ごとに書き換える。
        ColorGradingParameters parameters;
        RenderGraph::TextureHandle uber_output;
        uint32_t width = 0;
        uint32_t height = 0;
        bool agx_warned = false;  // AgX 未実装の警告を出したか（ビューごとに 1 回）
        uint64_t stack_hash = 0;  // VolumeStack のハッシュ（LUT の焼き直しの判定。D-PP-02）
        float exposure = 1.0f;    // 暫定の露出係数（FR-PP-03 で Exposure に置き換える）
        bool encode_srgb = false; // 出力が sRGB の形式でないとき、Final が符号化する
        bool dither = false;      // カメラの Dithering

      private:
        PostProcessViewState();
    };

    // LUT の焼き、Uber、Final の 3 つのパスを足す。scene_color は HDR の Scene Color、output は Rgba8Unorm か
    // Rgba8UnormSrgb。
    void AddPostProcessPasses(RenderGraph::RenderGraph& graph, const VolumeStack& stack, PostProcessViewState& state,
                              uint32_t width, uint32_t height, float exposure, bool dither,
                              RenderGraph::TextureHandle scene_color, RenderGraph::TextureHandle output);
}

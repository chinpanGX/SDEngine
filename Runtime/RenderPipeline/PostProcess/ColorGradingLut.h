#pragma once

#include <cstdint>
#include <filesystem>
#include <array>
#include <memory>

#include "Core/Result.h"
#include "RenderPipeline/PostProcess/ColorGradingParameters.h"

namespace SDEngine::RenderGraph
{
    class RenderGraph;
}

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class DescriptorHeap;
    class Device;
    class ComputePipelineState;
    class RootSignature;
    class ShaderCompiler;
    class Buffer;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    // Color Grading の 32^3 LUT（LogC 空間、R16G16B16A16_FLOAT。FR-PP-01、D-PP-02）。
    // パラメータのハッシュが変わったときだけ、コンピュートで焼き直す。
    class ColorGradingLut
    {
      public:
        static constexpr uint32_t SIZE = 32;

        [[nodiscard]] static Result<std::unique_ptr<ColorGradingLut>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_directory);

        ~ColorGradingLut();
        ColorGradingLut(const ColorGradingLut&) = delete;
        ColorGradingLut& operator=(const ColorGradingLut&) = delete;

        // 初回か、VolumeStack
        // のハッシュ（VolumeStack::ComputeHash。D-PP-02）が前と違うときだけ、焼くコマンドを積む（true）。同じなら何もしない（false）。
        // 焼いたあとは、LUT は SRV で読む状態になる。
        bool Bake(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::DescriptorHeap& heap,
                  const RenderHardwareInterface::RootSignature& root, const ColorGradingParameters& parameters,
                  uint64_t stack_hash);

        // 焼いた回数（テスト用）。
        [[nodiscard]] uint32_t GetBakeCount() const noexcept;
        // stack_hash で Bake を呼ぶと焼くか（まだ焼いていないか、前に焼いたときとハッシュが違う）。
        [[nodiscard]] bool NeedsBake(uint64_t stack_hash) const noexcept;
        [[nodiscard]] RenderHardwareInterface::Texture& GetTexture() noexcept;

      private:
        ColorGradingLut();

        // 効果の値（ColorGradingParameters.cpp の PackColorGradingEffects）を GPU に渡す Upload バッファ。
        // 焼きは毎フレームではないが、前の焼きがまだ読んでいる可能性があるので、輪にして使う。
        static constexpr uint32_t EFFECT_BUFFER_COUNT = 3;
        std::array<std::unique_ptr<RenderHardwareInterface::Buffer>, EFFECT_BUFFER_COUNT> effect_buffers;
        std::unique_ptr<RenderHardwareInterface::Texture> texture;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> pipeline;
        uint64_t last_hash = 0;
        uint32_t bake_count = 0;
        uint32_t effect_buffer_cursor = 0;
    };

    // LUT を焼くパスを足す（D-PP-02）。lut.NeedsBake(stack_hash) のフレームだけ足し、足したら true を返す。
    // 足さないフレームは、前に焼いた LUT（グラフの外のテクスチャ）をそのまま読める。
    // heap、root、parameters は、グラフの実行が終わるまで生きていること。
    bool AddColorGradingLutPass(RenderGraph::RenderGraph& graph, ColorGradingLut& lut,
                                const RenderHardwareInterface::DescriptorHeap& heap,
                                const RenderHardwareInterface::RootSignature& root,
                                const ColorGradingParameters& parameters, uint64_t stack_hash);
}

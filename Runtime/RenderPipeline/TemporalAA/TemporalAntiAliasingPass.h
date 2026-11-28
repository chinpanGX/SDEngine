#pragma once

#include <cstdint>
#include <filesystem>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;
    struct TemporalHistory;

    // 現在のフレームを混ぜる割合の既定（URP 17.7.0 の TemporalAA.cs の m_FrameInfluence）。
    inline constexpr float TAA_FRAME_INFLUENCE = 0.1f;

    // TAA のパスの入力（FR-RND-06）。history が nullptr なら TAA を掛けない。
    struct TemporalAntiAliasingInputs
    {
        RenderGraph::TextureHandle scene_color;    // プリエクスポージャ済みの HDR（ジッタあり）
        RenderGraph::TextureHandle motion_vectors; // 今の UV - 前の UV（ジッタなし）
        RenderGraph::TextureHandle depth;          // Reverse-Z
        TemporalHistory* history = nullptr;
        float frame_influence = TAA_FRAME_INFLUENCE;
    };

    // TAA の PSO を作って state に入れる。
    [[nodiscard]] Result<void> CreateTemporalAntiAliasingPipeline(RenderHardwareInterface::Device& device,
                                                                  const RenderHardwareInterface::RootSignature& root,
                                                                  RenderHardwareInterface::ShaderCompiler& compiler,
                                                                  const std::filesystem::path& shader_directory,
                                                                  PostProcessViewState& state);

    // 履歴の 2 枚を width x height にそろえる。大きさが変わるフレームだけ作り直し、valid を false にする。
    // 前のテクスチャは GPU の完了を待って解放する。フレームごとに、グラフを組む前に呼ぶ。
    [[nodiscard]] Result<void> EnsureTemporalHistory(RenderHardwareInterface::Device& device,
                                                     RenderHardwareInterface::DescriptorHeap& heap,
                                                     RenderHardwareInterface::FrameResources& frames,
                                                     TemporalHistory& history, uint32_t width, uint32_t height);

    // TAA のパスを足し、出力（履歴の書く側）を返す。以降の PP はこれを Scene Color として読む。履歴の読む側と
    // 書く側を入れ替え、frame_index を 1 進め、valid を true にする。RHI に 2D の UAV が無いので、コンピュートでは
    // なくフルスクリーンの三角形で書く。
    RenderGraph::TextureHandle AddTemporalAntiAliasingPass(RenderGraph::RenderGraph& graph, PostProcessViewState& state,
                                                           const TemporalAntiAliasingInputs& inputs);
}

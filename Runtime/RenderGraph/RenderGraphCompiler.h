#pragma once

#include <cstdint>

#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/ResourceState.h"

// Compile() の中身。GPU を使わず、パスの宣言だけから実行の計画を作る（RenderGraph.cpp が呼ぶ）。
namespace SDEngine::RenderGraph::Detail
{
    // TransientResourcePool が作るリソースの、作ったときの状態（Texture::CreateRenderTarget と同じ）。
    inline constexpr RenderHardwareInterface::ResourceState TRANSIENT_INITIAL_STATE =
        RenderHardwareInterface::ResourceState::RenderTarget;

    // 登録の順を実行順の基本にし（並べ替えない）、宣言から依存（各パスが読むリソースを最後に書いた前のパス）を求める。
    // まだどのパスも書いていないリソース（取り込んだものを除く）を読む宣言は、プログラムのバグとして Check で止める。
    // 依存は前のパスにだけ向くので、循環は起きない。結果は compiled の pass_order と dependencies に入れる。
    void BuildExecutionOrder(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                             CompiledGraph& compiled);

    // 根（RenderPass::is_root か、カリングを許さないパス）から、依存を逆にたどり、たどれなかったパスを
    // compiled.pass_culled に印し、pass_order から外す。リソースは、実行するパスのどれかが作る・読む・書く
    // ものだけを scratch_resource_live に印す。BuildExecutionOrder のあと、PlanBarriers の前に呼ぶ。GPU を使わない。
    void CullPasses(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                    CompiledGraph& compiled);

    // リソースごとに、実行の一覧（カリングされたパスを除く）の中で最初に使うパスと最後に使うパスの位置を求め、
    // compiled.scratch_resource_lifetimes にリソースの番号の並びで入れる。使うとは、作る・読む・書くこと。
    // 使わないリソース（取り込んだものを含む）は IsUsed() が false。CullPasses のあとに呼ぶ。GPU を使わない。
    void ComputeLifetimes(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                          CompiledGraph& compiled);

    // 実行順に沿ってリソースごとの状態を追い、各パスの前に要る遷移と、フレームの終わりに取り込んだリソースを
    // final_state へ、トランジェントを作ったときの状態へ戻す遷移を作る。BuildExecutionOrder のあとに呼ぶ。結果は
    // compiled の barriers、pass_barrier_ranges、 final_barrier_range に入れる。状態は、まずリソース全体で追う。
    void PlanBarriers(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                      CompiledGraph& compiled);

    // キューの間の同期を作る（compiled.queue_syncs）。PlanBarriers と ComputeLifetimes のあとに呼ぶ。
    // compiled.pass_queue を使う。mode は、Execute が遷移を出す方式。Enhanced のときだけ、読みの状態どうしの遷移を
    // Compute の読みと重ねる。従来のバリアでは、Compute のキューは、ピクセルシェーダの読みを含む状態のリソースを
    // 使えないので、重ねない。
    void PlanQueueSyncs(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                        CompiledGraph& compiled, RenderHardwareInterface::BarrierMode mode);

    // PlanBarriers の結果から、方式ごとに実際に出す遷移の本数を数える（確保しない）。リソースの状態が
    // 変わらない遷移（Common と Present など、D3D12 の状態が同じもの）は、どちらの方式でも出さない。Enhanced は
    // さらに、Sync / Access / Layout の組（ToEnhancedBarrier）が同じ遷移を出さない。
    [[nodiscard]] uint32_t CountEmittedBarriers(const CompiledGraph& compiled,
                                                RenderHardwareInterface::BarrierMode mode) noexcept;
}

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

    // 実行順に沿ってリソースごとの状態を追い、各パスの前に要る遷移と、フレームの終わりに取り込んだリソースを
    // final_state へ、トランジェントを作ったときの状態へ戻す遷移を作る。BuildExecutionOrder のあとに呼ぶ。結果は
    // compiled の barriers、pass_barrier_ranges、 final_barrier_range に入れる。状態は、まずリソース全体で追う。
    void PlanBarriers(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                      CompiledGraph& compiled);
}

#pragma once

#include <memory>

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;

    // ビューごとに、フレームをまたいで持つ状態（FR-GV-01）。LUT、自動露出などのポストプロセスの状態を持つ。Scene View
    // と Game View が 1 つずつ持つので、Scene View の露出が Game View に混ざらない。VolumeStack
    // は、呼び出し側がカメラごとに 持って Render に渡す（13_Volume §3.2）。作るのは
    // DeferredRenderer::CreateViewRenderState。ビューを作るときに 1 回だけ
    // 作り、定常状態でヒープを確保しない（NFR-11）。
    struct ViewRenderState
    {
        ViewRenderState();
        explicit ViewRenderState(std::unique_ptr<PostProcessViewState> post);
        ~ViewRenderState();
        ViewRenderState(ViewRenderState&&) noexcept;
        ViewRenderState& operator=(ViewRenderState&&) noexcept;

        std::unique_ptr<PostProcessViewState> post_state;
    };
}

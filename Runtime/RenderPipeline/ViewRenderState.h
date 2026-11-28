#pragma once

#include <memory>

#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;

    // ビューごとに、フレームをまたいで持つ状態（FR-GV-01）。LUT、自動露出などのポストプロセスの状態と、
    // そのビューのカメラでブレンドした VolumeStack（13_Volume §3.2）を持つ。Scene View と Game View が 1 つずつ
    // 持つので、Scene View の露出が Game View に混ざらない。volume_stack は、呼び出し側が volume_manager で
    // ブレンドして Render に渡す。作るのは DeferredRenderer::CreateViewRenderState。ビューを作るときに 1 回だけ
    // 作り、定常状態でヒープを確保しない（NFR-11）。
    struct ViewRenderState
    {
        ViewRenderState();
        explicit ViewRenderState(std::unique_ptr<PostProcessViewState> post);
        ~ViewRenderState();
        ViewRenderState(ViewRenderState&&) noexcept;
        ViewRenderState& operator=(ViewRenderState&&) noexcept;

        std::unique_ptr<PostProcessViewState> post_state;
        VolumeStack volume_stack;
        VolumeManager volume_manager;
    };
}

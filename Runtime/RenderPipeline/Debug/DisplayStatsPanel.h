#pragma once

namespace SDEngine
{
    class FrameStats;
}

namespace SDEngine::RenderPipeline
{
    // 「Display Stats」パネル（FR-DBG-02）が読む元。渡したものは、解除（nullptr を渡す）まで生かしておく。
    // メインスレッドだけで呼ぶ。
    void SetDisplayStatsPanelSource(const FrameStats* stats);
}

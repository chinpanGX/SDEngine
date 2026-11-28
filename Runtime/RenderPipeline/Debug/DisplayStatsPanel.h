#pragma once

namespace SDEngine
{
    class FrameStats;
}

namespace SDEngine::RenderPipeline
{
    // 「Display Stats」パネルが読む元。渡したものは、解除（nullptr を渡す）まで生かしておく。
    // メインスレッドだけで呼ぶ。
    void SetDisplayStatsPanelSource(const FrameStats* stats);
}

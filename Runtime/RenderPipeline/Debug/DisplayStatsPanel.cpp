#include "pch.h"

#include "RenderPipeline/Debug/DisplayStatsPanel.h"

#include "Core/DebugPanel.h"
#include "Core/FrameStats.h"

// 「Display Stats」パネル（FR-DBG-02）。Rendering Debugger の登録の仕組み（FR-DBG-01）に、このファイル 1 つで足す。
// FPS、CPU 時間、GPU 時間（ReadOnlyValue）と、CPU / GPU 時間の履歴（LineGraph）を、FrameStats から書く。
namespace SDEngine::RenderPipeline
{
    namespace
    {
        // メインスレッドだけで読み書きする。
        const FrameStats* source_stats = nullptr;
    }

    void SetDisplayStatsPanelSource(const FrameStats* stats)
    {
        source_stats = stats;
    }
}

namespace
{
    class DisplayStatsPanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(SDEngine::DebugPanelBuilder& builder) override
        {
            builder.SetName("Display Stats");
            builder.AddReadOnlyValue("FPS", "float", {.tooltip = "履歴の CPU 時間の平均の逆数"});
            builder.AddReadOnlyValue("CPU", "float", {.unit = "ms", .tooltip = "メインループ 1 回の CPU 時間"});
            builder.AddReadOnlyValue("GPU", "float", {.unit = "ms", .tooltip = "フレームの最初と最後の GPU 時間の差"});
            builder.AddLineGraph("CPU_history", SDEngine::FrameStats::kDefaultHistoryLength);
            builder.AddLineGraph("GPU_history", SDEngine::FrameStats::kDefaultHistoryLength);
        }

        void WriteValues(SDEngine::DebugValueWriter& writer) override
        {
            const SDEngine::FrameStats* stats = SDEngine::RenderPipeline::source_stats;
            if (stats == nullptr)
            {
                return;
            }
            writer.Set("FPS", stats->GetFps());
            writer.Set("CPU", stats->GetCpuMilliseconds());
            writer.Set("GPU", stats->GetGpuMilliseconds());
            writer.SetLineGraph("CPU_history", stats->GetCpuHistory());
            writer.SetLineGraph("GPU_history", stats->GetGpuHistory());
        }
    };

    SDENGINE_DEBUG_PANEL(DisplayStatsPanel);
}

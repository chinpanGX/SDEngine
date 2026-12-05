#include "pch.h"

#include <format>

#include <nlohmann/json.hpp>

#include "Core/DebugPanel.h"
#include "RenderGraph/PassTimingAverager.h"

// 「Render Graph」パネル。Rendering Debugger の登録の仕組みに、このファイル 1 つで
// 足す。Render Graph Viewer のウィジェット（renderGraphMatrix）を 1 つ持つ。グラフの情報は、パネルの値ではなく
// RenderGraphSnapshot イベントで届くので、WriteValues はグラフには何も書かない。
// パスごとの GPU 時間の表（Pass timings）と合計は、PassTimingAverager の値を書く。
namespace SDEngine::RenderGraph
{
    namespace
    {
        // メインスレッドだけで読み書きする。
        const PassTimingAverager* source_averager = nullptr;

        // 合計の欄の書式。パネルは、文字列を作らずに同じ書式で書く。
        constexpr std::string_view PASS_TIMING_TOTAL_FORMAT = "{} ms（フレーム {} ms）";
    }

    void SetPassTimingPanelSource(const PassTimingAverager* averager)
    {
        source_averager = averager;
    }

    std::string FormatPassTimingTotal(const PassTimingAverager& averager)
    {
        return std::format(PASS_TIMING_TOTAL_FORMAT, DebugFixed{averager.GetTotalMilliseconds()},
                           DebugFixed{averager.GetFrameMilliseconds()});
    }
}

namespace
{
    class RenderGraphPanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(SDEngine::DebugPanelBuilder& builder) override
        {
            builder.SetName("Render Graph");
            builder.AddRenderGraphMatrix("graph");
            builder.AddTable("pass_timings", {{.name = "pass", .ftype = "string"}, {.name = "ms", .ftype = "float"}},
                             {.tooltip = "パスごとの GPU 時間（直近 60 フレームの平均）"});
            builder.AddReadOnlyValue("pass_timings_total", "string",
                                     {.tooltip = "パスの時間の合計と、フレームの最初と最後のタイムスタンプの差"});
        }

        void WriteValues(SDEngine::DebugValueWriter& writer) override
        {
            const SDEngine::RenderGraph::PassTimingAverager* averager = SDEngine::RenderGraph::source_averager;
            if (averager == nullptr)
            {
                return;
            }
            writer.BeginTable("pass_timings");
            for (const SDEngine::RenderGraph::PassTimingAverage& pass : averager->GetAverages())
            {
                if (!pass.is_culled)
                {
                    writer.AddTextCell(pass.name);
                    writer.AddCell(pass.average_milliseconds);
                    writer.EndRow();
                }
            }
            writer.SetFormat("pass_timings_total", SDEngine::RenderGraph::PASS_TIMING_TOTAL_FORMAT,
                             SDEngine::DebugFixed{averager->GetTotalMilliseconds()},
                             SDEngine::DebugFixed{averager->GetFrameMilliseconds()});
        }
    };

    SDENGINE_DEBUG_PANEL(RenderGraphPanel);
}

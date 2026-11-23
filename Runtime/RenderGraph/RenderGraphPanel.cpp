#include "pch.h"

#include <format>

#include <nlohmann/json.hpp>

#include "Core/DebugPanel.h"
#include "RenderGraph/PassTimingAverager.h"

// 「Render Graph」パネル（FR-DBG-04、FR-DBG-03）。Rendering Debugger の登録の仕組み（FR-DBG-01）に、このファイル 1 つで
// 足す。Render Graph Viewer のウィジェット（renderGraphMatrix）を 1 つ持つ。グラフの情報は、パネルの値ではなく
// RenderGraphSnapshot イベント（FR-RG-06）で届くので、WriteValues はグラフには何も書かない。
// パスごとの GPU 時間の表（S-07 の Pass timings）と合計は、PassTimingAverager の値を書く。
namespace SDEngine::RenderGraph
{
    namespace
    {
        // メインスレッドだけで読み書きする。
        const PassTimingAverager* source_averager = nullptr;
    }

    void SetPassTimingPanelSource(const PassTimingAverager* averager)
    {
        source_averager = averager;
    }

    std::string FormatPassTimingTotal(const PassTimingAverager& averager)
    {
        return std::format("{:.3f} ms（フレーム {:.3f} ms）", averager.GetTotalMilliseconds(),
                           averager.GetFrameMilliseconds());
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
            nlohmann::json rows = nlohmann::json::array();
            for (const SDEngine::RenderGraph::PassTimingAverage& pass : averager->GetAverages())
            {
                if (!pass.is_culled)
                {
                    rows.push_back(nlohmann::json::array({pass.name, pass.average_milliseconds}));
                }
            }
            writer.Set("pass_timings", std::move(rows));
            writer.Set("pass_timings_total", SDEngine::RenderGraph::FormatPassTimingTotal(*averager));
        }
    };

    SDENGINE_DEBUG_PANEL(RenderGraphPanel);
}

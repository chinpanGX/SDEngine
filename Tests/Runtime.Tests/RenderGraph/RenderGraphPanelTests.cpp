#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/DebugPanel.h"
#include "RenderGraph/PassTimingAverager.h"

// FR-DBG-04: 「Render Graph」パネルが、Rendering Debugger の登録の仕組みに、ファイル 1 つで入っている。
// 定義は、C# の ViewModel テストと共有のデータ（Tests/Data/Debugger/render_graph_panel.json。D-TST-09）。
// FR-DBG-03 で、パスごとの GPU 時間の表と合計のウィジェットを足した。
TEST_CASE("the Render Graph panel is registered with the matrix, the pass timing table and its total")
{
    const nlohmann::json expected = nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(
        SDEngine::Tests::FindRepositoryRoot() / "Tests/Data/Debugger/render_graph_panel.json"));
    CHECK(SDEngine::WriteDebugPanelDefinition("Render Graph") == expected);
}

TEST_CASE("the Render Graph panel writes the average time of each pass and the total")
{
    namespace Rg = SDEngine::RenderGraph;
    Rg::PassTimingAverager averager(60);
    averager.SetPasses({"Depth", "Lit"}, {"Unused"});
    const std::vector<Rg::PassTiming> timings = {{"Depth", 1.0}, {"Lit", 2.0}};
    averager.AddFrame(timings, 3.2);

    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("Render Graph");
    REQUIRE(panel != nullptr);

    SDEngine::DebugValueWriter without_source;
    panel->WriteValues(without_source);
    CHECK(without_source.GetValues().empty());

    Rg::SetPassTimingPanelSource(&averager);
    SDEngine::DebugValueWriter writer;
    panel->WriteValues(writer);
    Rg::SetPassTimingPanelSource(nullptr);

    const nlohmann::json& values = writer.GetValues();
    REQUIRE(values["pass_timings"].size() == 2);
    CHECK(values["pass_timings"][0][0] == "Depth");
    CHECK(values["pass_timings"][0][1].get<double>() == doctest::Approx(1.0));
    CHECK(values["pass_timings"][1][0] == "Lit");
    CHECK(values["pass_timings"][1][1].get<double>() == doctest::Approx(2.0));
    CHECK(values["pass_timings_total"] == "3.000 ms（フレーム 3.200 ms）");
}

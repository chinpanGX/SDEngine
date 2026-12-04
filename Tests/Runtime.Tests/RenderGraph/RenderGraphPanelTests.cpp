#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/AllocationCounter.h"
#include "Common/TestFiles.h"
#include "Core/DebugPanel.h"
#include "RenderGraph/PassTimingAverager.h"

namespace
{
    // 受け取った値の数と、最後の文字だけを覚える sink。自分では確保しない。
    class CountingSink final : public SDEngine::IDebugValueSink
    {
      public:
        void WriteValue(std::string_view /*widget_id*/, const nlohmann::json& /*value*/) override
        {
        }

        void WriteText(std::string_view /*widget_id*/, std::string_view value) override
        {
            this->text_length = value.copy(this->text.data(), this->text.size());
        }

        void WriteLineGraph(std::string_view /*widget_id*/, std::span<const float> /*points*/) override
        {
        }

        void BeginTable(std::string_view /*widget_id*/) override
        {
        }

        void WriteCell(const nlohmann::json& /*value*/) override
        {
            ++this->cell_count;
        }

        void WriteTextCell(std::string_view /*text*/) override
        {
            ++this->cell_count;
        }

        void EndRow() override
        {
            ++this->row_count;
        }

        [[nodiscard]] std::string_view GetText() const
        {
            return {this->text.data(), this->text_length};
        }

        int32_t cell_count = 0;
        int32_t row_count = 0;

      private:
        std::array<char, SDEngine::DebugValueWriter::TEXT_CAPACITY> text = {};
        size_t text_length = 0;
    };
}

// 「Render Graph」パネルが、Rendering Debugger の登録の仕組みに、ファイル 1 つで入っている。
// 定義は、C# の ViewModel テストと共有のデータ（Tests/Data/Debugger/render_graph_panel.json）。
// パスごとの GPU 時間の表と合計のウィジェットも持つ。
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

// ゲーム画面のオーバーレイは、表示中に一定の間隔でこの書き方で読む。JSON と同じ文字を、ヒープを確保せずに書く。
TEST_CASE("the Render Graph panel writes the same values to a sink without allocating")
{
    namespace Rg = SDEngine::RenderGraph;
    Rg::PassTimingAverager averager(60);
    averager.SetPasses({"Depth", "a pass with a name longer than the small string buffer"}, {"Unused"});
    const std::vector<Rg::PassTiming> timings = {{"Depth", 1.0},
                                                 {"a pass with a name longer than the small string buffer", 2.0}};
    averager.AddFrame(timings, 3.2);

    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("Render Graph");
    REQUIRE(panel != nullptr);

    Rg::SetPassTimingPanelSource(&averager);
    CountingSink sink;
    const uint64_t allocations_before = SDEngine::Tests::GetThreadAllocationCount();
    {
        SDEngine::DebugValueWriter writer(sink, false);
        panel->WriteValues(writer);
    }
    const uint64_t allocations = SDEngine::Tests::GetThreadAllocationCount() - allocations_before;
    Rg::SetPassTimingPanelSource(nullptr);

    CHECK(allocations == 0);
    CHECK(sink.row_count == 2);
    CHECK(sink.cell_count == 4);
    CHECK(sink.GetText() == "3.000 ms（フレーム 3.200 ms）");
}

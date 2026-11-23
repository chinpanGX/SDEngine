#include <cstdint>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/DebugPanel.h"
#include "Core/FrameStats.h"
#include "RenderPipeline/Debug/DisplayStatsPanel.h"

namespace
{
    nlohmann::json ReadTestDataJson(const std::string& relative_path)
    {
        return nlohmann::json::parse(
            SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Data" / relative_path));
    }
}

// FR-DBG-02: 一覧に現れ、定義に FPS、CPU、GPU の要素と 2 つのグラフがある。C# の ViewModel
// のテストと同じデータを使う（D-TST-09）。
TEST_CASE("the Display Stats panel definition matches the shared test data")
{
    CHECK(SDEngine::WriteDebugPanelDefinition("Display Stats") ==
          ReadTestDataJson("Debugger/debug_panel_display_stats.json"));
}

TEST_CASE("the Display Stats graphs are as long as the FrameStats history")
{
    const nlohmann::json definition = SDEngine::WriteDebugPanelDefinition("Display Stats");
    REQUIRE(definition.is_object());
    for (const nlohmann::json& widget : definition["widgets"])
    {
        if (widget["widget"] == "lineGraph")
        {
            CHECK(widget["length"] == SDEngine::FrameStats::kDefaultHistoryLength);
        }
    }
}

TEST_CASE("the Display Stats panel writes the FrameStats values and histories")
{
    SDEngine::FrameStats stats(SDEngine::FrameStats::kDefaultHistoryLength);
    for (uint32_t frame = 0; frame < 5; ++frame)
    {
        stats.AddFrame({.cpu_milliseconds = 10.0f, .gpu_milliseconds = 4.0f});
    }
    SDEngine::RenderPipeline::SetDisplayStatsPanelSource(&stats);
    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("Display Stats");
    REQUIRE(panel != nullptr);
    SDEngine::DebugValueWriter writer;
    panel->WriteValues(writer);
    SDEngine::RenderPipeline::SetDisplayStatsPanelSource(nullptr);

    const nlohmann::json& values = writer.GetValues();
    CHECK(values["FPS"].get<float>() == doctest::Approx(100.0f));
    CHECK(values["CPU"].get<float>() == doctest::Approx(10.0f));
    CHECK(values["GPU"].get<float>() == doctest::Approx(4.0f));
    REQUIRE(values["CPU_history"].size() == 5);
    CHECK(values["GPU_history"][4].get<float>() == doctest::Approx(4.0f));
}

TEST_CASE("the Display Stats panel writes nothing without a source")
{
    SDEngine::RenderPipeline::SetDisplayStatsPanelSource(nullptr);
    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("Display Stats");
    REQUIRE(panel != nullptr);
    SDEngine::DebugValueWriter writer;
    panel->WriteValues(writer);
    CHECK(writer.GetValues().empty());
}

#include <cstdint>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/DebugPanel.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h"

// GI パネル（FR-DBG-11）の定義、ウィジェットから設定への反映、Hash Occupancy の履歴。
namespace
{
    nlohmann::json ReadTestDataJson(const char* path)
    {
        return nlohmann::json::parse(
            SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Data" / path));
    }

    nlohmann::json ReadValues(SDEngine::IDebugPanel& panel)
    {
        SDEngine::DebugValueWriter writer;
        panel.WriteValues(writer);
        return writer.GetValues();
    }
}

TEST_CASE("the GI panel definition matches the test data")
{
    CHECK(SDEngine::WriteDebugPanelDefinition("GI") == ReadTestDataJson("Debugger/debug_panel_surface_cache.json"));
}

TEST_CASE("the GI panel widgets write the GI debug settings")
{
    using namespace SDEngine::RenderPipeline;
    SurfaceCacheDebugSettings& settings = GetSurfaceCacheDebugSettings();
    settings = {};
    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("GI");
    REQUIRE(panel != nullptr);

    CHECK(panel->SetWidget("debugView", "CellIndex"));
    CHECK(settings.view == SurfaceCacheDebugView::CellIndex);
    CHECK(ReadValues(*panel)["debugView"] == "Cell Index");
    CHECK(panel->SetWidget("debugView", "GI Only"));
    CHECK(settings.view == SurfaceCacheDebugView::GiOnly);
    CHECK_FALSE(panel->SetWidget("debugView", "NoSuchView"));
    CHECK(settings.view == SurfaceCacheDebugView::GiOnly);

    CHECK(panel->SetWidget("rayVisualization", true));
    CHECK(settings.ray_visualization);
    CHECK(panel->SetWidget("selectedPixelX", 12));
    CHECK(panel->SetWidget("selectedPixelY", 34));
    CHECK(settings.selected_pixel_x == 12);
    CHECK(settings.selected_pixel_y == 34);
    CHECK_FALSE(panel->SetWidget("selectedPixelX", "12"));

    CHECK(panel->Invoke("resetCache"));
    CHECK(settings.reset_requested);
    CHECK(ReadValues(*panel)["description"].is_string());
    settings = {};
}

TEST_CASE("the GI panel hash occupancy keeps the last 300 points of used / capacity")
{
    using namespace SDEngine::RenderPipeline;
    SurfaceCacheDebugSettings& settings = GetSurfaceCacheDebugSettings();
    settings = {};
    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("GI");
    REQUIRE(panel != nullptr);

    PushSurfaceCacheDebugStatistics(250, 1000);
    nlohmann::json values = ReadValues(*panel);
    REQUIRE(values["hashOccupancy"].size() == 1);
    CHECK(values["hashOccupancy"][0].get<float>() == doctest::Approx(0.25f));
    CHECK(values["patches"] == "250 / 1000");

    for (uint32_t used = 1; used <= SurfaceCacheDebugSettings::OCCUPANCY_HISTORY_LENGTH; ++used)
    {
        PushSurfaceCacheDebugStatistics(used, 1000);
    }
    values = ReadValues(*panel);
    REQUIRE(values["hashOccupancy"].size() == SurfaceCacheDebugSettings::OCCUPANCY_HISTORY_LENGTH);
    // 一番古い 0.25 は捨てられ、1/1000 から 300/1000 が古い順に並ぶ。
    CHECK(values["hashOccupancy"][0].get<float>() == doctest::Approx(0.001f));
    CHECK(values["hashOccupancy"][299].get<float>() == doctest::Approx(0.3f));
    CHECK(values["patches"] == "300 / 1000");
    // 時間の読む先が無いときは 0 を出す。
    CHECK(values["allocateMs"].get<float>() == 0.0f);
    settings = {};
}

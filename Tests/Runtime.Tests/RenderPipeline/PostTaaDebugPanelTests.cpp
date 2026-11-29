#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/DebugPanel.h"
#include "RenderPipeline/Debug/DebugViewSettings.h"
#include "RenderPipeline/Debug/PostTaaDebugSettings.h"

// 「Post / TAA」パネルの定義と、ウィジェットから設定への反映。
namespace
{
    nlohmann::json ReadTestDataJson(const char* path)
    {
        return nlohmann::json::parse(
            SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Data" / path));
    }

    // パネルの値を JSON で読む。
    nlohmann::json ReadValues(SDEngine::IDebugPanel& panel)
    {
        SDEngine::DebugValueWriter writer;
        panel.WriteValues(writer);
        return writer.GetValues();
    }
}

TEST_CASE("the Post / TAA panel definition matches the test data")
{
    CHECK(SDEngine::WriteDebugPanelDefinition("Post / TAA") == ReadTestDataJson("Debugger/debug_panel_post_taa.json"));
}

TEST_CASE("the Post / TAA view widget switches the debug view mode of the view")
{
    using namespace SDEngine::RenderPipeline;
    constexpr int32_t VIEW = 3;
    DebugViewSettings settings;
    SetPostTaaDebugPanelSource(&settings, VIEW);
    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("Post / TAA");
    REQUIRE(panel != nullptr);

    CHECK(panel->SetWidget("view", "motion_vectors"));
    CHECK(settings.GetDebugViewMode(VIEW) == DebugViewMode::MotionVectors);
    CHECK(ReadValues(*panel)["view"] == "Motion Vectors");
    CHECK(panel->SetWidget("view", "TAA History Rejection"));
    CHECK(settings.GetDebugViewMode(VIEW) == DebugViewMode::TaaHistoryRejection);
    CHECK_FALSE(panel->SetWidget("view", "no_such_mode"));
    CHECK(settings.GetDebugViewMode(VIEW) == DebugViewMode::TaaHistoryRejection);

    // ほかのパネルの表示のときは None を表示する。
    CHECK(settings.SetDebugViewMode(VIEW, DebugViewMode::Albedo));
    CHECK(ReadValues(*panel)["view"] == "None");
    CHECK(panel->SetWidget("view", "none"));
    CHECK(settings.GetDebugViewMode(VIEW) == DebugViewMode::None);
    SetPostTaaDebugPanelSource(nullptr, 0);
}

TEST_CASE("the Post / TAA bool widgets set the histogram and jitter switches")
{
    using namespace SDEngine::RenderPipeline;
    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("Post / TAA");
    REQUIRE(panel != nullptr);
    PostTaaDebugSettings& settings = GetPostTaaDebugSettings();
    settings = {};

    CHECK(panel->SetWidget("exposureHistogram", true));
    CHECK(settings.show_exposure_histogram);
    CHECK(panel->SetWidget("freezeJitter", true));
    CHECK(settings.freeze_jitter);
    CHECK_FALSE(panel->SetWidget("freezeJitter", "false"));
    CHECK(settings.freeze_jitter);
    CHECK_FALSE(panel->SetWidget("ev100", 1.0f));
    settings.exposure_ev100 = 7.5f;
    const nlohmann::json values = ReadValues(*panel);
    CHECK(values["exposureHistogram"] == true);
    CHECK(values["freezeJitter"] == true);
    CHECK(values["ev100"] == 7.5f);
    CHECK(panel->SetWidget("exposureHistogram", false));
    CHECK_FALSE(settings.show_exposure_histogram);
    settings = {};
}

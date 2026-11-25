#include <algorithm>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/AutoRegistry.h"
#include "Core/DebugPanel.h"
#include "RenderPipeline/Toon/ToonDebugView.h"

// FR-DBG-09 テスト 1、2。Toon パネルの登録と、ウィジェットから表示の種類への反映。
namespace
{
    using SDEngine::RenderPipeline::ToonDebugViewMode;

    std::vector<std::string> ReadStrings(const nlohmann::json& definition, const char* widget_id, const char* key)
    {
        std::vector<std::string> result;
        for (const nlohmann::json& widget : definition["widgets"])
        {
            if (widget["name"] == widget_id && widget.contains(key))
            {
                for (const nlohmann::json& item : widget[key])
                {
                    result.push_back(item.get<std::string>());
                }
            }
        }
        return result;
    }
}

TEST_CASE("the Toon panel is registered and lists the seven view modes")
{
    const auto entries = SDEngine::AutoRegistry<SDEngine::DebugPanelEntry>::GetEntries();
    CHECK(std::ranges::any_of(entries, [](const auto& entry) { return entry.name == "Toon"; }));
    const nlohmann::json definition = SDEngine::WriteDebugPanelDefinition("Toon");
    REQUIRE(definition.is_object());
    CHECK(ReadStrings(definition, "view", "enumValues") ==
          std::vector<std::string>{"Off", "Shading", "Shadow", "GI Equalization", "Rim", "Emission", "Outline Only"});
    CHECK(ReadStrings(definition, "view", "enumIds") ==
          std::vector<std::string>{"off", "shading", "shadow", "gi_equalization", "rim", "emission", "outline_only"});
}

TEST_CASE("changing the Toon panel widget sets the toon view mode")
{
    using namespace SDEngine::RenderPipeline;
    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("Toon");
    REQUIRE(panel != nullptr);
    GetToonDebugSettings().view = ToonDebugViewMode::Off;
    CHECK(panel->SetWidget("view", "outline_only"));
    CHECK(GetToonDebugSettings().view == ToonDebugViewMode::OutlineOnly);
    CHECK(panel->SetWidget("view", "gi_equalization"));
    CHECK(GetToonDebugSettings().view == ToonDebugViewMode::GiEqualization);
    CHECK_FALSE(panel->SetWidget("view", "no_such_mode"));
    CHECK_FALSE(panel->SetWidget("other", "rim"));
    CHECK(GetToonDebugSettings().view == ToonDebugViewMode::GiEqualization);
    CHECK(panel->SetWidget("view", "off"));
    CHECK(GetToonDebugSettings().view == ToonDebugViewMode::Off);
}

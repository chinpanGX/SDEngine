#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/DebugPanel.h"

// FR-DBG-04: 「Render Graph」パネルが、Rendering Debugger の登録の仕組みに、ファイル 1 つで入っている。
// 定義は、C# の ViewModel テストと共有のデータ（Tests/Data/Debugger/render_graph_panel.json。D-TST-09）。
TEST_CASE("the Render Graph panel is registered and has one render graph matrix widget")
{
    const nlohmann::json expected = nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(
        SDEngine::Tests::FindRepositoryRoot() / "Tests/Data/Debugger/render_graph_panel.json"));
    CHECK(SDEngine::WriteDebugPanelDefinition("Render Graph") == expected);
}

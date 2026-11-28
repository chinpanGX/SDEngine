#include <array>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Core/DebugPanel.h"
#include "RenderPipeline/ImGui/DebugOverlayLayout.h"

// FR-DBG-12 のオーバーレイの要素の一覧。登録の定義から作り、ImGui は呼ばない。
namespace
{
    using SDEngine::DebugPanelBuilder;
    using SDEngine::DebugValueWriter;
    using SDEngine::DebugWidgetKind;

    // 9 種類のウィジェットを 1 つずつ持つ、このテストだけのパネル。
    class AllKindsPanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(DebugPanelBuilder& builder) override
        {
            constexpr std::array<std::string_view, 2> MODES = {"Off", "On"};
            builder.SetName("AllKinds");
            builder.AddEnum("mode", "Mode", MODES);
            builder.AddBool("enabled");
            builder.AddInt("count", {.min = 0.0f, .max = 8.0f});
            builder.AddFloat("scale");
            builder.AddButton("reset");
            builder.AddReadOnlyValue("status", "string");
            builder.AddTable("rows", {{.name = "name", .ftype = "string"}});
            builder.AddLineGraph("history", 4);
            builder.AddRenderGraphMatrix("matrix");
        }

        void WriteValues(DebugValueWriter& writer) override
        {
            static_cast<void>(writer);
        }
    };

    class SecondPanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(DebugPanelBuilder& builder) override
        {
            builder.SetName("Second");
            builder.AddBool("flag");
        }

        void WriteValues(DebugValueWriter& writer) override
        {
            static_cast<void>(writer);
        }
    };

    std::vector<SDEngine::DebugPanelEntry> MakeEntries()
    {
        return {SDEngine::MakeDebugPanelEntry<AllKindsPanel>(), SDEngine::MakeDebugPanelEntry<SecondPanel>()};
    }
}

TEST_CASE("overlay layout lists every registered widget with its name and kind")
{
    const std::vector<SDEngine::DebugPanelEntry> entries = MakeEntries();
    SDEngine::DebugPanels panels(entries);

    const SDEngine::RenderPipeline::DebugOverlayLayout layout =
        SDEngine::RenderPipeline::BuildDebugOverlayLayout(panels.GetDefinitions(), panels.GetRevision());

    REQUIRE(layout.panels.size() == 2);
    CHECK(layout.panels[0].name == "AllKinds");
    CHECK(layout.panels[1].name == "Second");
    CHECK(layout.revision == panels.GetRevision());

    const std::array<std::pair<std::string_view, DebugWidgetKind>, 9> expected = {{
        {"mode", DebugWidgetKind::Enum},
        {"enabled", DebugWidgetKind::Bool},
        {"count", DebugWidgetKind::Int},
        {"scale", DebugWidgetKind::Float},
        {"reset", DebugWidgetKind::Button},
        {"status", DebugWidgetKind::ReadOnlyValue},
        {"rows", DebugWidgetKind::Table},
        {"history", DebugWidgetKind::LineGraph},
        {"matrix", DebugWidgetKind::RenderGraphMatrix},
    }};
    const auto& elements = layout.panels[0].elements;
    REQUIRE(elements.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        CAPTURE(i);
        CHECK(elements[i].name == expected[i].first);
        CHECK(elements[i].kind == expected[i].second);
        CHECK(elements[i].panel == "AllKinds");
    }
    REQUIRE(layout.panels[1].elements.size() == 1);
    CHECK(layout.panels[1].elements[0].name == "flag");

    // ImGui に渡すラベルは、パネルをまたいで ID がぶつからないように、パネル名を ## の後ろに持つ。
    CHECK(elements[1].label == "enabled##AllKinds/enabled");
    // Combo の項目は '\0' 区切りで、最後に '\0' がもう 1 つ付く。
    CHECK(elements[0].enum_items == std::string("Off\0On\0\0", 8));

    // --dump-debug-overlay の overlayElements は、要素ごとに 1 行（全パネルの合計）。
    const nlohmann::json written = SDEngine::RenderPipeline::WriteDebugOverlayElements(layout);
    REQUIRE(written.is_array());
    REQUIRE(written.size() == 10);
    CHECK(written[1]["panel"] == "AllKinds");
    CHECK(written[1]["name"] == "enabled");
    CHECK(written[1]["kind"] == "bool");
    CHECK(written[9]["panel"] == "Second");
}

TEST_CASE("overlay layout is rebuilt only when the definition revision changes")
{
    const std::vector<SDEngine::DebugPanelEntry> entries = MakeEntries();
    SDEngine::DebugPanels panels(entries);
    SDEngine::RenderPipeline::DebugOverlayLayout layout;

    CHECK(SDEngine::RenderPipeline::UpdateDebugOverlayLayout(layout, panels));
    REQUIRE(layout.panels.size() == 2);
    const std::string* first_label = &layout.panels[0].elements[0].label;

    // 版が同じあいだは作り直さない（ラベルの文字列もそのまま）。
    CHECK_FALSE(SDEngine::RenderPipeline::UpdateDebugOverlayLayout(layout, panels));
    CHECK_FALSE(SDEngine::RenderPipeline::UpdateDebugOverlayLayout(layout, panels));
    CHECK(&layout.panels[0].elements[0].label == first_label);

    panels.MarkChanged();
    CHECK(SDEngine::RenderPipeline::UpdateDebugOverlayLayout(layout, panels));
    CHECK(layout.revision == panels.GetRevision());
    CHECK_FALSE(SDEngine::RenderPipeline::UpdateDebugOverlayLayout(layout, panels));
}

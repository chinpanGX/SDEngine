#include <algorithm>
#include <array>
#include <memory>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/DebugPanel.h"

namespace
{
    nlohmann::json ReadTestDataJson(const std::string& relative_path)
    {
        return nlohmann::json::parse(
            SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests/Data" / relative_path));
    }

    // Describe を呼び直す数を数えるパネル（MarkChanged のテスト用）。
    class CountingPanel final : public SDEngine::IDebugPanel
    {
      public:
        explicit CountingPanel(uint32_t* count) : describe_count(count)
        {
        }

        void Describe(SDEngine::DebugPanelBuilder& builder) override
        {
            ++*this->describe_count;
            builder.SetName("Counting");
            builder.AddBool("flag");
        }

        void WriteValues(SDEngine::DebugValueWriter& writer) override
        {
            writer.Set("flag", true);
        }

      private:
        uint32_t* describe_count;
    };
}

// 新しいファイル 1 つで足したパネルが、登録簿に現れる。
TEST_CASE("a debug panel added in one new file appears in the registry")
{
    const auto entries = SDEngine::AutoRegistry<SDEngine::DebugPanelEntry>::GetEntries();
    CHECK(std::ranges::any_of(entries, [](const SDEngine::DebugPanelEntry& entry) { return entry.name == "Dummy"; }));
}

TEST_CASE("the dummy panel definition matches the shared test data")
{
    CHECK(SDEngine::WriteDebugPanelDefinition("Dummy") == ReadTestDataJson("Debugger/debug_panel_dummy.json"));
}

TEST_CASE("an unknown panel name has no definition")
{
    CHECK(SDEngine::WriteDebugPanelDefinition("NoSuchPanel").is_null());
}

TEST_CASE("DebugPanels creates the registered panels and finds them by name")
{
    SDEngine::DebugPanels panels;
    CHECK(panels.GetPanelCount() >= 1);
    CHECK(panels.Find("Dummy") != nullptr);
    CHECK(panels.Find("NoSuchPanel") == nullptr);
}

TEST_CASE("every widget kind is written with the vocabulary of the type information")
{
    SDEngine::DebugPanelBuilder builder;
    builder.SetName("All");
    constexpr std::array<std::string_view, 2> MODES = {"Off", "On"};
    builder.AddEnum("mode", "Mode", MODES);
    builder.AddBool(
        "flag", {.tooltip = "help", .visible_if = nlohmann::json{{"op", "=="}, {"field", "mode"}, {"value", "On"}}});
    builder.AddInt("count", {.min = 1.0f, .max = 9.0f, .step = 1.0f});
    builder.AddReadOnlyValue("fps", "float", {.unit = "fps"});
    builder.AddTable("rows", {{.name = "pass", .ftype = "string"}, {.name = "ms", .ftype = "float"}});
    builder.AddRenderGraphMatrix("graph");

    const nlohmann::json json = SDEngine::WriteDebugPanelDefinition(builder.GetDefinition());
    REQUIRE(json["widgets"].size() == 6);
    CHECK(json["widgets"][0] ==
          nlohmann::json{{"name", "mode"}, {"ftype", "enum"}, {"enum", "Mode"}, {"enumValues", {"Off", "On"}}});
    CHECK(json["widgets"][1]["ftype"] == "bool");
    CHECK(json["widgets"][1]["meta"]["tooltip"] == "help");
    CHECK(json["widgets"][1]["visibleIf"]["field"] == "mode");
    CHECK(json["widgets"][2]["meta"]["step"] == 1.0);
    CHECK(json["widgets"][3] ==
          nlohmann::json{{"name", "fps"}, {"widget", "readonly"}, {"ftype", "float"}, {"meta", {{"unit", "fps"}}}});
    CHECK(json["widgets"][4]["widget"] == "table");
    CHECK(json["widgets"][4]["columns"][1] == nlohmann::json{{"name", "ms"}, {"ftype", "float"}});
    CHECK(json["widgets"][5] == nlohmann::json{{"name", "graph"}, {"widget", "renderGraphMatrix"}});
}

TEST_CASE("MarkChanged increases the revision and describes the panels again")
{
    uint32_t describe_count = 0;
    const std::array<SDEngine::DebugPanelEntry, 1> entries = {SDEngine::DebugPanelEntry{
        .name = "Counting", .create = [&describe_count] { return std::make_unique<CountingPanel>(&describe_count); }}};
    SDEngine::DebugPanels panels(entries);
    const int32_t first = panels.GetRevision();
    CHECK(panels.GetDefinitions().size() == 1);
    CHECK(describe_count == 1);
    CHECK(panels.GetDefinitions().size() == 1);
    CHECK(describe_count == 1);

    panels.MarkChanged();
    CHECK(panels.GetRevision() == first + 1);
    CHECK(panels.GetDefinitions().size() == 1);
    CHECK(describe_count == 2);
}

TEST_CASE("Find with a subscription id returns a separate instance of the panel")
{
    uint32_t describe_count = 0;
    const std::array<SDEngine::DebugPanelEntry, 1> entries = {SDEngine::DebugPanelEntry{
        .name = "Counting", .create = [&describe_count] { return std::make_unique<CountingPanel>(&describe_count); }}};
    SDEngine::DebugPanels panels(entries);
    SDEngine::IDebugPanel* base = panels.Find("Counting");
    REQUIRE(base != nullptr);

    // "<パネル名>@<購読の ID>" は、同じ型の別のインスタンス。同じ ID なら同じインスタンスを返す。
    SDEngine::IDebugPanel* instance = panels.Find("Counting@Lighting");
    REQUIRE(instance != nullptr);
    CHECK(instance != base);
    CHECK(panels.Find("Counting@Lighting") == instance);
    CHECK(panels.Find("Counting@Other") != instance);

    // 無い名前、空の ID、空の名前は見つからない。インスタンスは定義の一覧に入らない。
    CHECK(panels.Find("NoSuch@Lighting") == nullptr);
    CHECK(panels.Find("Counting@") == nullptr);
    CHECK(panels.Find("@Lighting") == nullptr);
    CHECK(panels.GetDefinitions().size() == 1);
    CHECK(panels.GetPanelCount() == 1);
}

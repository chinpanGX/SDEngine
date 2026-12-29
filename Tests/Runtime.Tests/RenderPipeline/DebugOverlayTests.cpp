#include <array>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>

#include "Common/AllocationCounter.h"
#include "Core/DebugPanel.h"
#include "Core/Input.h"
#include "RenderPipeline/ImGui/DebugOverlay.h"

// ゲーム画面のオーバーレイ。ImGui のコンテキストだけを作り、GPU には描かない。
namespace
{
    using SDEngine::DebugPanelBuilder;
    using SDEngine::DebugValueWriter;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::RenderPipeline::DebugOverlay;

    constexpr int32_t KEY_BACKSPACE = 0x08;
    constexpr int32_t KEY_TAB = 0x09;
    constexpr int32_t KEY_SPACE = 0x20;
    constexpr int32_t KEY_DOWN = 0x28;

    // テスト 3 の Enum の値（SetWidget で変わる）。
    std::string g_choice = "Off";

    // 9 種類のウィジェットを持ち、値を書くパネル。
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
            constexpr std::array<float, 4> HISTORY = {1.0f, 2.0f, 3.0f, 4.0f};
            writer.Set("mode", "On");
            writer.Set("enabled", true);
            writer.Set("count", 3);
            writer.Set("scale", 0.5f);
            writer.Set("status", "ok");
            writer.Set("rows", nlohmann::json::array({nlohmann::json::array({"a"}), {{"name", "b"}}}));
            writer.SetLineGraph("history", HISTORY);
        }
    };

    // Enum を 1 つだけ持ち、SetWidget で g_choice を変えるパネル。
    class ChoicePanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(DebugPanelBuilder& builder) override
        {
            constexpr std::array<std::string_view, 2> MODES = {"Off", "On"};
            builder.SetName("Choice");
            builder.AddEnum("mode", "Mode", MODES);
        }

        void WriteValues(DebugValueWriter& writer) override
        {
            writer.Set("mode", g_choice);
        }

        bool SetWidget(std::string_view widget_id, const nlohmann::json& value) override
        {
            if (widget_id != "mode" || !value.is_string())
            {
                return false;
            }
            g_choice = value.get<std::string>();
            return true;
        }
    };

    // テストごとに ImGui のコンテキストを作って消す。
    struct ImGuiScope
    {
        ImGuiScope()
        {
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            io.Fonts->AddFontDefault();
            io.DisplaySize = ImVec2(1280.0f, 720.0f);
            io.DeltaTime = 1.0f / 60.0f;
        }
        ~ImGuiScope()
        {
            ImGui::DestroyContext();
        }
        ImGuiScope(const ImGuiScope&) = delete;
        ImGuiScope& operator=(const ImGuiScope&) = delete;
    };

    void RunFrame(DebugOverlay& overlay)
    {
        overlay.BeforeFrame(1280, 720);
        ImGui::NewFrame();
        overlay.DrawWindows();
        ImGui::Render();
    }

    InputEvent Key(InputEventType type, int32_t key, bool ctrl = false)
    {
        return InputEvent{.type = type, .key = key, .ctrl = ctrl};
    }

    // キーを押して離す（それぞれ数フレーム回す）。
    void PressKey(DebugOverlay& overlay, int32_t key)
    {
        std::vector<InputEvent> play;
        const std::array<InputEvent, 1> down = {Key(InputEventType::KeyDown, key)};
        overlay.FilterInput(down, play);
        RunFrame(overlay);
        RunFrame(overlay);
        const std::array<InputEvent, 1> up = {Key(InputEventType::KeyUp, key)};
        overlay.FilterInput(up, play);
        RunFrame(overlay);
        RunFrame(overlay);
    }
}

TEST_CASE("overlay draws every widget kind without allocating between refreshes")
{
    ImGuiScope scope;
    const std::vector<SDEngine::DebugPanelEntry> entries = {SDEngine::MakeDebugPanelEntry<AllKindsPanel>()};
    SDEngine::DebugPanels panels(entries);
    DebugOverlay overlay(panels);
    overlay.SetVisible(true);

    RunFrame(overlay);
    RunFrame(overlay);

    const auto before = SDEngine::Tests::GetThreadAllocationCount();
    for (int i = 0; i < 3; ++i)
    {
        RunFrame(overlay);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}

TEST_CASE("overlay re-reads values once after a change from the registry")
{
    ImGuiScope scope;
    g_choice = "Off";
    const std::vector<SDEngine::DebugPanelEntry> entries = {SDEngine::MakeDebugPanelEntry<ChoicePanel>()};
    SDEngine::DebugPanels panels(entries);
    DebugOverlay overlay(panels);
    overlay.SetVisible(true);
    RunFrame(overlay);
    RunFrame(overlay);

    // エディタからの変更と同じ経路で変えると値の版が増え、次のフレームだけ読み直す（確保する）。
    const uint32_t revision = panels.GetValueRevision();
    CHECK(SDEngine::ApplyDebugSetWidget(panels, "Choice", "mode", "On"));
    CHECK(panels.GetValueRevision() == revision + 1);
    CHECK_FALSE(SDEngine::ApplyDebugSetWidget(panels, "Choice", "missing", "On"));
    CHECK(panels.GetValueRevision() == revision + 1);

    const auto before_refresh = SDEngine::Tests::GetThreadAllocationCount();
    RunFrame(overlay);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() > before_refresh);

    const auto after_refresh = SDEngine::Tests::GetThreadAllocationCount();
    RunFrame(overlay);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == after_refresh);
}

TEST_CASE("overlay toggles with ctrl backspace and holds keys only while ImGui wants them")
{
    ImGuiScope scope;
    const std::vector<SDEngine::DebugPanelEntry> entries = {SDEngine::MakeDebugPanelEntry<ChoicePanel>()};
    SDEngine::DebugPanels panels(entries);
    DebugOverlay overlay(panels);
    std::vector<InputEvent> play;
    const std::array<InputEvent, 1> w_key = {Key(InputEventType::KeyDown, 'W')};
    const std::array<InputEvent, 1> toggle = {Key(InputEventType::KeyDown, KEY_BACKSPACE, true)};

    CHECK_FALSE(overlay.FilterInput(w_key, play));
    CHECK(play.size() == 1);

    CHECK(overlay.FilterInput(toggle, play));
    CHECK(overlay.IsVisible());
    CHECK(play.empty());

    RunFrame(overlay);
    RunFrame(overlay);
    overlay.FilterInput(w_key, play);
    CHECK(play.empty());

    CHECK(overlay.FilterInput(toggle, play));
    CHECK_FALSE(overlay.IsVisible());
    overlay.FilterInput(w_key, play);
    CHECK(play.size() == 1);
}

TEST_CASE("overlay changes an enum through the keyboard and the registry")
{
    ImGuiScope scope;
    g_choice = "Off";
    const std::vector<SDEngine::DebugPanelEntry> entries = {SDEngine::MakeDebugPanelEntry<ChoicePanel>()};
    SDEngine::DebugPanels panels(entries);
    DebugOverlay overlay(panels);
    overlay.SetVisible(true);

    RunFrame(overlay);
    RunFrame(overlay);
    PressKey(overlay, KEY_TAB);
    PressKey(overlay, KEY_SPACE);
    PressKey(overlay, KEY_DOWN);
    PressKey(overlay, KEY_SPACE);

    CHECK(g_choice == "On");
}

TEST_CASE("overlay keeps text while it wants the keyboard")
{
    ImGuiScope scope;
    const std::vector<SDEngine::DebugPanelEntry> entries = {SDEngine::MakeDebugPanelEntry<ChoicePanel>()};
    SDEngine::DebugPanels panels(entries);
    DebugOverlay overlay(panels);
    overlay.SetVisible(true);
    RunFrame(overlay);
    RunFrame(overlay);
    REQUIRE(overlay.WantsKeyboard());

    std::vector<InputEvent> play;
    const std::array<InputEvent, 2> events = {InputEvent{.type = InputEventType::Text, .text = "あ"},
                                              Key(InputEventType::KeyRepeat, 'A')};
    overlay.FilterInput(events, play);
    CHECK(play.empty());
}

TEST_CASE("overlay passes the end of a composition")
{
    ImGuiScope scope;
    const std::vector<SDEngine::DebugPanelEntry> entries = {SDEngine::MakeDebugPanelEntry<ChoicePanel>()};
    SDEngine::DebugPanels panels(entries);
    DebugOverlay overlay(panels);
    overlay.SetVisible(true);
    RunFrame(overlay);
    RunFrame(overlay);
    REQUIRE(overlay.WantsKeyboard());

    // オーバーレイがキーを取ると、窓は変換中の文字を確定させる。その文字と変換の終わりは、欄に届ける。
    std::vector<InputEvent> play;
    const std::array<InputEvent, 3> events = {
        Key(InputEventType::KeyDown, 'A'),
        InputEvent{.type = InputEventType::Text, .text = "日本", .generation = 3},
        InputEvent{.type = InputEventType::Composition, .generation = 3},
    };
    overlay.FilterInput(events, play);
    REQUIRE(play.size() == 2);
    CHECK(play[0].type == InputEventType::Text);
    CHECK(play[0].text == "日本");
    CHECK(play[1].type == InputEventType::Composition);
    CHECK(play[1].text.empty());

    overlay.SetVisible(false);
    CHECK_FALSE(overlay.WantsKeyboard());
}

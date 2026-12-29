#include <cmath>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontLibrary.h"
#include "Asset/Font/TextLayout.h"
#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/TaskScheduler.h"
#include "EditorLink/UiSceneFixture.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/ScrollRect.h"
#include "Scene/UI/ScrollRectState.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiFonts.h"
#include "Scene/UI/UiGraphicTint.h"
#include "Scene/UI/UiInputFieldDraw.h"

namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Quaternion;
    using SDEngine::TextRange;
    using SDEngine::Vector2;
    using SDEngine::Asset::TextCaretPosition;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::InputContentType;
    using SDEngine::Scene::InputField;
    using SDEngine::Scene::InputFieldState;
    using SDEngine::Scene::InputLineType;
    using SDEngine::Scene::IsEditing;
    using SDEngine::Scene::KeyCode;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::ScrollMovementType;
    using SDEngine::Scene::ScrollRect;
    using SDEngine::Scene::ScrollRectState;
    using SDEngine::Scene::SystemDesc;
    using SDEngine::Scene::Text;
    using SDEngine::Scene::TextHorizontalAlignment;
    using SDEngine::Scene::TextVerticalAlignment;
    using SDEngine::Scene::UiGraphicTint;
    using SDEngine::Scene::UiInputFieldDraw;
    using SDEngine::Scene::WasChangedByUser;
    using SDEngine::Scene::WasSubmitted;
    using SDEngine::Tests::TestGuid;

    constexpr float CENTER_X = 200.0f;
    constexpr float CENTER_Y = 150.0f;
    constexpr float TOLERANCE = 0.01f;
    constexpr const char* DEFAULT_TEXT = "田中一二三";

    // Windows の仮想キーコード。
    constexpr int32_t KEY_BACKSPACE = 0x08;
    constexpr int32_t KEY_ENTER = 0x0D;
    constexpr int32_t KEY_ESCAPE = 0x1B;
    constexpr int32_t KEY_SPACE = 0x20;
    constexpr int32_t KEY_END = 0x23;
    constexpr int32_t KEY_HOME = 0x24;
    constexpr int32_t KEY_LEFT = 0x25;
    constexpr int32_t KEY_UP = 0x26;
    constexpr int32_t KEY_RIGHT = 0x27;
    constexpr int32_t KEY_DOWN = 0x28;
    constexpr int32_t KEY_DELETE = 0x2E;

    // スクリプトの代わりのシステム。中身は、テストがフレームごとに替える。
    class ScriptSystem final : public SDEngine::Scene::ISystem
    {
      public:
        explicit ScriptSystem(const std::function<void()>* script) : script(script)
        {
        }

        void Update(SDEngine::Scene::SystemContext&) override
        {
            if (*this->script)
            {
                (*this->script)();
            }
        }

      private:
        const std::function<void()>* script;
    };

    struct FieldOptions
    {
        std::string text = DEFAULT_TEXT;
        Vector2 center = {CENTER_X, CENTER_Y};
        Vector2 size = {200.0f, 30.0f};
        InputLineType line_type = InputLineType::SingleLine;
        InputContentType content_type = InputContentType::Standard;
        TextHorizontalAlignment horizontal = TextHorizontalAlignment::Left;
        TextVerticalAlignment vertical = TextVerticalAlignment::Middle;
        Quaternion rotation;
        bool read_only = false;
        // 空なら、Text Component を作る。
        std::optional<Guid> text_component;
        bool has_placeholder = false;
        bool enabled = true;
        // 真なら、Scroll Rect（中心 (200, 150)、200 × 100、Clamped、Inertia なし）の中身（200 × 300、上揃え）に置く。
        // center は見ない。欄の中心は (200, 150)。
        bool in_scroll_rect = false;
        float frame_seconds = 0.125f;
    };

    // 画面は 400 × 300、倍率 1。再生中で、フォーカスを持った状態から始める。
    // 入力は InputCollector に入れ、登録された UI のシステムを SystemRunner で回す。
    struct FieldFixture
    {
        explicit FieldFixture(const FieldOptions& options = {}) : frame_seconds(options.frame_seconds)
        {
            std::vector<SystemDesc> table;
            const auto& systems = SDEngine::Scene::SystemRegistry::Get();
            for (const char* name :
                 {"PlayInputSystem", "UiPointerSystem", "UiScrollSystem", "UiSelectableSystem", "UiInputFieldSystem",
                  "UiInputFieldVisualSystem", "UiSelectableColorSystem", "UiLayoutSystem", "UiInputFieldLayoutSystem"})
            {
                const auto desc = systems.Find(name);
                REQUIRE(desc.has_value());
                table.push_back(desc->get());
            }
            table.push_back(
                SDEngine::Tests::MakeDesc("FieldScript", FrameTiming::Simulation,
                                          [this]() { return std::make_unique<ScriptSystem>(&this->script); }, {}));
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(PlayState::Playing);
            this->ui.scene.SetUiScreenSize({400, 300});
            SDEngine::Scene::SetUiFonts(&this->fonts);
            // 利用者のクリップボードを変えないように、変数につなぐ。
            this->play_input.read_clipboard = [this]() { return this->clipboard; };
            this->play_input.write_clipboard = [this](std::string_view value) { this->clipboard = value; };
            this->canvas = this->ui.MakeCanvas();
            this->field = this->MakeField(options);
            this->play_input.collector.Collect(std::initializer_list<InputEvent>{
                {.type = InputEventType::FocusGained}, {.type = InputEventType::MouseMove, .x = 10.0f, .y = 10.0f}});
            this->RunFrame();
        }

        ~FieldFixture()
        {
            SDEngine::Scene::SetUiFonts(nullptr);
        }

        FieldFixture(const FieldFixture&) = delete;
        FieldFixture& operator=(const FieldFixture&) = delete;

        Entity MakeField(const FieldOptions& options)
        {
            Entity parent = *this->canvas;
            RectTransform rect{.anchor_min = {0.0f, 0.0f},
                               .anchor_max = {0.0f, 0.0f},
                               .anchored_position = options.center,
                               .size_delta = options.size};
            if (options.in_scroll_rect)
            {
                this->scroll = this->ui.MakeImage(*this->canvas, {.size_delta = {200.0f, 100.0f}});
                parent = this->ui.MakeRect(*this->scroll, RectTransform{.anchor_min = {0.5f, 1.0f},
                                                                        .anchor_max = {0.5f, 1.0f},
                                                                        .size_delta = {200.0f, 300.0f},
                                                                        .pivot = {0.5f, 1.0f}});
                this->scroll->Add(ScrollRect{
                    .content = {parent.GetGuid()}, .movement_type = ScrollMovementType::Clamped, .inertia = false});
                rect.anchor_min = rect.anchor_max = {0.5f, 1.0f};
                rect.anchored_position = {0.0f, -50.0f};
            }
            Entity entity = this->ui.MakeImage(parent, rect, {.local_rotation = options.rotation});
            InputField component;
            component.enabled = options.enabled;
            component.target_graphic = {entity.GetGuid()};
            component.text = options.text;
            component.line_type = options.line_type;
            component.content_type = options.content_type;
            component.read_only = options.read_only;
            if (options.text_component)
            {
                component.text_component = {*options.text_component};
            }
            else
            {
                Entity text = this->MakeStretched(entity);
                text.Add(Text{.font_size = 20.0f,
                              .horizontal_alignment = options.horizontal,
                              .vertical_alignment = options.vertical});
                component.text_component = {text.GetGuid()};
            }
            if (options.has_placeholder)
            {
                Entity placeholder = this->MakeStretched(entity);
                placeholder.Add(Text{.text = "入力", .font_size = 20.0f});
                component.placeholder = {placeholder.GetGuid()};
            }
            entity.Add(component);
            return entity;
        }

        Entity MakeStretched(Entity parent)
        {
            return this->ui.MakeRect(
                parent,
                RectTransform{.anchor_min = {0.0f, 0.0f}, .anchor_max = {1.0f, 1.0f}, .size_delta = {0.0f, 0.0f}});
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->ui.scene, this->controller.BeginFrame(), this->frame_seconds, &this->play_input);
        }

        void RunFrames(uint32_t count)
        {
            for (uint32_t frame = 0; frame < count; ++frame)
            {
                this->RunFrame();
            }
        }

        void Send(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
            this->RunFrame();
        }

        // 1 フレームだけ、Simulation でスクリプトを動かす。
        void RunScript(std::function<void()> body)
        {
            this->script = std::move(body);
            this->RunFrame();
            this->script = nullptr;
        }

        void Press(float x, float y = CENTER_Y)
        {
            this->Send({{.type = InputEventType::MouseMove, .x = x, .y = y},
                        {.type = InputEventType::MouseDown, .button = MouseButton::Left}});
        }

        void Move(float x, float y = CENTER_Y)
        {
            this->Send({{.type = InputEventType::MouseMove, .x = x, .y = y}});
        }

        void Release()
        {
            this->Send({{.type = InputEventType::MouseUp, .button = MouseButton::Left}});
        }

        void Click(float x, float y = CENTER_Y)
        {
            this->Press(x, y);
            this->Release();
        }

        // 押して、同じフレームに離す。
        void Type(int32_t key, bool shift = false)
        {
            this->Send({{.type = InputEventType::KeyDown, .key = key, .shift = shift},
                        {.type = InputEventType::KeyUp, .key = key}});
        }

        void TypeWithControl(int32_t key)
        {
            this->Send({{.type = InputEventType::KeyDown, .key = key, .ctrl = true},
                        {.type = InputEventType::KeyUp, .key = key}});
        }

        void KeyDown(int32_t key)
        {
            this->Send({{.type = InputEventType::KeyDown, .key = key}});
        }

        void KeyUp(int32_t key)
        {
            this->Send({{.type = InputEventType::KeyUp, .key = key}});
        }

        void TypeText(std::string text)
        {
            this->Send({{.type = InputEventType::Text, .text = std::move(text)}});
        }

        [[nodiscard]] InputField& GetField()
        {
            return this->field->Get<InputField>();
        }

        [[nodiscard]] const std::string& GetText() const
        {
            return this->field->Read<InputField>().text;
        }

        [[nodiscard]] const InputFieldState& GetState() const
        {
            return this->field->Read<InputFieldState>();
        }

        [[nodiscard]] TextCaretPosition GetCaret() const
        {
            return this->GetState().editor.GetCaret();
        }

        [[nodiscard]] TextRange GetSelection() const
        {
            return this->GetState().editor.GetSelection();
        }

        [[nodiscard]] Entity GetTextEntity()
        {
            const std::optional<Entity> found =
                this->ui.scene.FindEntity(this->field->Read<InputField>().text_component.guid);
            REQUIRE(found.has_value());
            return *found;
        }

        [[nodiscard]] const UiInputFieldDraw& GetDraw()
        {
            const Entity text = this->GetTextEntity();
            REQUIRE(text.Has<UiInputFieldDraw>());
            return text.Read<UiInputFieldDraw>();
        }

        // カーソルの左端。Text Component の四角の左からの距離（ずらす前）。
        [[nodiscard]] float GetCaretX()
        {
            const UiInputFieldDraw& draw = this->GetDraw();
            REQUIRE(draw.caret.has_value());
            return draw.caret->min.x - draw.clip.min.x;
        }

        [[nodiscard]] bool IsPlaceholderHidden()
        {
            const std::optional<Entity> found =
                this->ui.scene.FindEntity(this->field->Read<InputField>().placeholder.guid);
            REQUIRE(found.has_value());
            return found->Has<UiGraphicTint>() && found->Read<UiGraphicTint>().is_hidden;
        }

        // Input と PlayInput の両方で、同じ値に見えること。
        void CheckKey(int32_t key, bool down, bool pressed, bool released) const
        {
            CAPTURE(key);
            const SDEngine::Scene::Input api(&this->play_input);
            const auto code = static_cast<KeyCode>(key);
            CHECK(this->play_input.down.Test(key) == down);
            CHECK(this->play_input.pressed.Test(key) == pressed);
            CHECK(this->play_input.released.Test(key) == released);
            CHECK(api.GetKey(code) == down);
            CHECK(api.GetKeyDown(code) == pressed);
            CHECK(api.GetKeyUp(code) == released);
        }

        float frame_seconds;
        std::function<void()> script;
        std::string clipboard;
        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Tests::UiSceneFixture ui;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
        // プロジェクトの無い FontLibrary。空の参照で、内蔵のフォントを引く。
        SDEngine::Asset::AssetRegistry registry;
        SDEngine::Asset::FontLibrary fonts{this->registry, std::filesystem::path(),
                                           std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / "Runtime" / "Resources"};
        std::optional<Entity> canvas;
        std::optional<Entity> scroll;
        std::optional<Entity> field;
    };

    // 失敗したときに、値が読めるようにする。
    void CheckRange(TextRange value, TextRange expected)
    {
        CHECK(value.begin == expected.begin);
        CHECK(value.end == expected.end);
    }

    bool IsNear(float value, float expected)
    {
        return std::abs(value - expected) <= TOLERANCE;
    }

    // 折り返す欄。左端は px の 165、上端は px の 100。
    FieldOptions MakeWrappedOptions(std::string text)
    {
        return {.text = std::move(text),
                .size = {70.0f, 100.0f},
                .line_type = InputLineType::MultiLine,
                .vertical = TextVerticalAlignment::Top};
    }
}

TEST_CASE("ui input field: press puts the caret at the nearest gap")
{
    struct Case
    {
        float x;
        uint32_t offset;
    };
    // 字の左端に置く実装では、129 と 131 がどちらも 3 になる。
    for (const Case& expected : {Case{129.0f, 3}, Case{131.0f, 6}, Case{290.0f, 15}})
    {
        CAPTURE(expected.x);
        FieldFixture fixture;
        CHECK(!IsEditing(*fixture.field));
        fixture.Press(expected.x);
        CHECK(IsEditing(*fixture.field));
        CHECK(fixture.GetCaret().offset == expected.offset);
        CHECK(fixture.play_input.ui_keyboard.focused == fixture.field->GetGuid());
    }
}

TEST_CASE("ui input field: press on a wrapped line")
{
    {
        FieldFixture fixture(MakeWrappedOptions(DEFAULT_TEXT));
        fixture.Press(166.0f, 140.0f);
        CHECK(fixture.GetCaret() == TextCaretPosition{.offset = 9, .at_line_end = false});
    }
    FieldFixture fixture(MakeWrappedOptions(DEFAULT_TEXT));
    fixture.Press(234.0f, 110.0f);
    // 次の行の頭に出す実装では、x が 0 になる。
    CHECK(fixture.GetCaret() == TextCaretPosition{.offset = 9, .at_line_end = true});
    CHECK(IsNear(fixture.GetCaretX(), 60.0f));
}

TEST_CASE("ui input field: press on a rotated field")
{
    // Z に 90 度。局所の x で -69 の点は、Canvas では中央から下へ 69。
    FieldFixture fixture({.rotation = Quaternion{0.0f, 0.0f, 0.70710678f, 0.70710678f}});
    fixture.Press(CENTER_X, CENTER_Y + 69.0f);
    REQUIRE(IsEditing(*fixture.field));
    CHECK(fixture.GetCaret().offset == 6);
}

TEST_CASE("ui input field: drag selects")
{
    FieldFixture fixture;
    fixture.Press(101.0f);
    CheckRange(fixture.GetSelection(), {0, 0});
    fixture.Move(151.0f);
    CheckRange(fixture.GetSelection(), {0, 9});
    // 枠の外では、一番近い字の間になる。
    fixture.Move(900.0f);
    CheckRange(fixture.GetSelection(), {0, 15});
    CHECK(fixture.GetDraw().selections.size() == 1);
}

TEST_CASE("ui input field: drag inside a scroll rect selects")
{
    {
        FieldFixture fixture({.in_scroll_rect = true});
        fixture.Press(101.0f);
        fixture.Move(151.0f, 135.0f);
        fixture.Move(151.0f, 125.0f);
        CheckRange(fixture.GetSelection(), {0, 9});
        const ScrollRectState& state = fixture.scroll->Read<ScrollRectState>();
        CHECK_FALSE(state.is_dragging);
        CHECK(state.offset.x == 0.0f);
        CHECK(state.offset.y == 0.0f);
    }
    // 無効な欄は、Scroll Rect にドラッグを譲らせない。
    FieldFixture fixture({.enabled = false, .in_scroll_rect = true});
    fixture.Press(101.0f);
    fixture.Move(151.0f, 135.0f);
    fixture.Move(151.0f, 125.0f);
    const ScrollRectState& state = fixture.scroll->Read<ScrollRectState>();
    CHECK(state.is_dragging);
    CHECK(state.offset.y == doctest::Approx(10.0f));
}

TEST_CASE("ui input field: double click selects a word")
{
    {
        FieldFixture fixture({.text = "今日は良い天気"});
        fixture.Click(105.0f);
        fixture.Click(105.0f);
        CheckRange(fixture.GetSelection(), {0, 6});
        // 一番近い字の間で語を探す実装では、6〜9 になる。
        fixture.Click(135.0f);
        fixture.Press(135.0f);
        CheckRange(fixture.GetSelection(), {0, 6});
        // 語を選んだあとは、離すまでドラッグで選択を変えない。
        fixture.Move(190.0f);
        CheckRange(fixture.GetSelection(), {0, 6});
    }
    FieldFixture fixture({.text = "hello world"});
    fixture.Click(170.0f);
    fixture.Click(170.0f);
    CheckRange(fixture.GetSelection(), {6, 11});
}

TEST_CASE("ui input field: slow or far presses are single")
{
    {
        FieldFixture fixture;
        fixture.Click(105.0f);
        // 2 回目の押しは、1 回目の 0.625 秒あと。
        fixture.RunFrames(3);
        fixture.Press(105.0f);
        CHECK(fixture.GetSelection().begin == fixture.GetSelection().end);
    }
    FieldFixture fixture;
    fixture.Click(105.0f);
    fixture.Press(110.0f);
    CHECK(fixture.GetSelection().begin == fixture.GetSelection().end);
}

TEST_CASE("ui input field: enter submits once")
{
    FieldFixture fixture;
    fixture.Click(290.0f);
    fixture.TypeText("X");
    CHECK(!WasSubmitted(*fixture.field));
    fixture.KeyDown(KEY_ENTER);
    CHECK(WasSubmitted(*fixture.field));
    CHECK(!IsEditing(*fixture.field));
    CHECK(fixture.GetText() == std::string(DEFAULT_TEXT) + "X");
    // 離すまで真にする実装では、ここも真になる。
    fixture.RunFrame();
    CHECK(!WasSubmitted(*fixture.field));
}

TEST_CASE("ui input field: press outside submits")
{
    SUBCASE("empty place")
    {
        FieldFixture fixture;
        fixture.Click(150.0f);
        fixture.Press(20.0f, 20.0f);
        CHECK(WasSubmitted(*fixture.field));
        CHECK(!IsEditing(*fixture.field));
        fixture.RunFrame();
        CHECK(!WasSubmitted(*fixture.field));
    }
    SUBCASE("another button")
    {
        FieldFixture fixture;
        Entity button = fixture.ui.MakeImage(*fixture.canvas, {.anchor_min = {0.0f, 0.0f},
                                                               .anchor_max = {0.0f, 0.0f},
                                                               .anchored_position = {200.0f, 250.0f},
                                                               .size_delta = {100.0f, 30.0f}});
        button.Add(SDEngine::Scene::Button{});
        fixture.RunFrame();
        fixture.Click(150.0f);
        fixture.Press(200.0f, 50.0f);
        CHECK(WasSubmitted(*fixture.field));
        CHECK(!IsEditing(*fixture.field));
    }
    SUBCASE("another input field")
    {
        FieldFixture fixture;
        const Entity other = fixture.MakeField({.center = {200.0f, 250.0f}});
        fixture.RunFrame();
        fixture.Click(150.0f);
        fixture.Press(150.0f, 50.0f);
        CHECK(WasSubmitted(*fixture.field));
        CHECK(!IsEditing(*fixture.field));
        CHECK(IsEditing(other));
        CHECK(!WasSubmitted(other));
        CHECK(fixture.play_input.ui_keyboard.focused == other.GetGuid());
    }
}

TEST_CASE("ui input field: escape restores the text")
{
    FieldFixture fixture;
    fixture.Click(290.0f);
    fixture.TypeText("X");
    REQUIRE(fixture.GetText() == std::string(DEFAULT_TEXT) + "X");
    fixture.KeyDown(KEY_ESCAPE);
    CHECK(fixture.GetText() == DEFAULT_TEXT);
    CHECK(!IsEditing(*fixture.field));
    CHECK(!WasSubmitted(*fixture.field));
    CHECK(WasChangedByUser(*fixture.field));
}

TEST_CASE("ui input field: enter in multi line")
{
    FieldFixture fixture({.line_type = InputLineType::MultiLine});
    fixture.Click(150.0f);
    fixture.Type(KEY_END);
    fixture.Type(KEY_ENTER);
    CHECK(fixture.GetText() == std::string(DEFAULT_TEXT) + "\n");
    CHECK(IsEditing(*fixture.field));
    CHECK(!WasSubmitted(*fixture.field));
    fixture.Press(20.0f, 20.0f);
    CHECK(WasSubmitted(*fixture.field));
    CHECK(!IsEditing(*fixture.field));
}

TEST_CASE("ui input field: keyboard is hidden while editing")
{
    FieldFixture fixture;
    // W は、欄を押す前から押したまま。
    fixture.KeyDown('W');
    fixture.CheckKey('W', true, true, false);
    fixture.Press(150.0f);
    fixture.CheckKey('W', false, false, false);
    fixture.KeyDown('A');
    fixture.CheckKey('W', false, false, false);
    fixture.CheckKey('A', false, false, false);
    fixture.KeyDown(KEY_ENTER);
    REQUIRE(!IsEditing(*fixture.field));
    fixture.CheckKey('W', false, false, false);
    fixture.CheckKey('A', false, false, false);
    fixture.CheckKey(KEY_ENTER, false, false, false);
    // 前から押していたキーは戻る。終えるために押したキーは、離すまで隠れる。
    fixture.RunFrame();
    fixture.CheckKey('W', true, false, false);
    fixture.CheckKey('A', false, false, false);
    fixture.CheckKey(KEY_ENTER, false, false, false);
    fixture.Send({{.type = InputEventType::KeyUp, .key = 'A'}, {.type = InputEventType::KeyUp, .key = KEY_ENTER}});
    fixture.CheckKey('W', true, false, false);
    fixture.CheckKey('A', false, false, false);
    fixture.CheckKey(KEY_ENTER, false, false, false);
    fixture.KeyDown('A');
    fixture.CheckKey('W', true, false, false);
    fixture.CheckKey('A', true, true, false);
}

TEST_CASE("ui input field: key axis is hidden")
{
    FieldFixture fixture({.frame_seconds = 0.1f});
    fixture.play_input.axis_settings.axes = {{.name = "Fire",
                                              .positive_button = "mouse 0",
                                              .alt_positive_button = "space",
                                              .gravity = 1.0f,
                                              .dead = 0.0f,
                                              .sensitivity = 3.0f}};
    const SDEngine::Scene::Input api(&fixture.play_input);
    fixture.KeyDown(KEY_SPACE);
    CHECK(IsNear(api.GetAxis("Fire"), 0.3f));
    CHECK(api.GetAxisRaw("Fire") == 1.0f);
    // 軸を隠さない実装では 0.6、2 回戻す実装では 0.1 になる。
    fixture.Press(150.0f);
    CHECK(IsNear(api.GetAxis("Fire"), 0.2f));
    CHECK(api.GetAxisRaw("Fire") == 0.0f);
}

TEST_CASE("ui input field: placeholder follows the text")
{
    FieldFixture fixture({.text = "", .has_placeholder = true});
    CHECK(!fixture.IsPlaceholderHidden());
    fixture.Press(150.0f);
    CHECK(fixture.IsPlaceholderHidden());
    fixture.Release();
    fixture.TypeText("a");
    CHECK(fixture.IsPlaceholderHidden());
    fixture.Type(KEY_BACKSPACE);
    REQUIRE(fixture.GetText().empty());
    CHECK(fixture.IsPlaceholderHidden());
    fixture.Press(20.0f, 20.0f);
    CHECK(!fixture.IsPlaceholderHidden());
}

TEST_CASE("ui input field: caret stays inside the frame")
{
    // 幅 240。枠は 200。
    FieldFixture fixture({.text = "一二三四五六七八九十百千"});
    const auto check_inside = [&fixture]() {
        const float right = fixture.GetCaretX() + fixture.GetDraw().offset.x + 2.0f;
        CHECK(right >= 0.0f);
        CHECK(right <= 200.0f + TOLERANCE);
        CHECK(right - 2.0f >= -TOLERANCE);
    };
    fixture.Click(110.0f);
    fixture.Type(KEY_END);
    CHECK(IsNear(fixture.GetDraw().offset.x, -42.0f));
    check_inside();
    // 終わりをそろえるだけの実装では、左へ動かすと量が変わる。
    fixture.Type(KEY_LEFT);
    CHECK(IsNear(fixture.GetDraw().offset.x, -42.0f));
    check_inside();
    fixture.Type(KEY_HOME);
    CHECK(IsNear(fixture.GetDraw().offset.x, 0.0f));
    check_inside();
}

TEST_CASE("ui input field: caret stays inside the frame vertically")
{
    FieldFixture fixture({.text = "一\n二\n三\n四",
                          .size = {200.0f, 60.0f},
                          .line_type = InputLineType::MultiLine,
                          .vertical = TextVerticalAlignment::Top});
    fixture.Click(110.0f, 125.0f);
    for (uint32_t line = 0; line < 3; ++line)
    {
        fixture.Type(KEY_DOWN);
    }
    const UiInputFieldDraw& draw = fixture.GetDraw();
    REQUIRE(draw.caret.has_value());
    const float bottom = draw.caret->min.y - draw.clip.min.y + draw.offset.y;
    CHECK(bottom >= -TOLERANCE);
    CHECK(bottom + draw.caret->size.y <= 60.0f + TOLERANCE);
    CHECK(draw.offset.y > 0.0f);
    for (uint32_t line = 0; line < 3; ++line)
    {
        fixture.Type(KEY_UP);
    }
    CHECK(IsNear(fixture.GetDraw().offset.y, 0.0f));
}

TEST_CASE("ui input field: caret stays inside a right aligned frame")
{
    {
        FieldFixture fixture({.text = "田中", .horizontal = TextHorizontalAlignment::Right});
        fixture.Click(150.0f);
        fixture.Type(KEY_END);
        // カーソルを字の終わりに置くだけの実装では 200 になり、全部が切り取られる。
        CHECK(IsNear(fixture.GetCaretX(), 198.0f));
        CHECK(fixture.GetDraw().offset.x == 0.0f);
        fixture.Type(KEY_LEFT);
        CHECK(IsNear(fixture.GetCaretX(), 180.0f));
        CHECK(fixture.GetDraw().offset.x == 0.0f);
    }
    {
        FieldFixture fixture({.text = "", .horizontal = TextHorizontalAlignment::Right});
        fixture.Click(150.0f);
        CHECK(IsNear(fixture.GetCaretX(), 198.0f));
        CHECK(fixture.GetDraw().offset.x == 0.0f);
    }
    FieldFixture fixture({.text = "", .horizontal = TextHorizontalAlignment::Center});
    fixture.Click(150.0f);
    CHECK(IsNear(fixture.GetCaretX(), 100.0f));
    CHECK(fixture.GetDraw().offset.x == 0.0f);
}

TEST_CASE("ui input field: removed while editing")
{
    enum class Removal
    {
        DestroyEntity,
        RemoveComponent,
        DeactivateSelf,
        DeactivateParent,
        Disable,
        DestroyTextComponent,
    };
    for (const Removal removal : {Removal::DestroyEntity, Removal::RemoveComponent, Removal::DeactivateSelf,
                                  Removal::DeactivateParent, Removal::Disable, Removal::DestroyTextComponent})
    {
        CAPTURE(static_cast<int>(removal));
        FieldFixture fixture;
        const Guid guid = fixture.field->GetGuid();
        fixture.Click(150.0f);
        fixture.KeyDown('A');
        REQUIRE(fixture.play_input.ui_keyboard.focused == guid);
        fixture.RunScript([&fixture, removal]() {
            switch (removal)
            {
            case Removal::DestroyEntity:
                fixture.ui.scene.DestroyEntity(*fixture.field);
                break;
            case Removal::RemoveComponent:
                fixture.field->Remove<InputField>();
                break;
            case Removal::DeactivateSelf:
                fixture.field->Get<EntityInfo>().is_active = false;
                break;
            case Removal::DeactivateParent:
                fixture.canvas->Get<EntityInfo>().is_active = false;
                break;
            case Removal::Disable:
                fixture.GetField().interactable = false;
                break;
            case Removal::DestroyTextComponent:
                fixture.ui.scene.DestroyEntity(fixture.GetTextEntity());
                break;
            }
        });
        fixture.KeyDown('B');
        const std::optional<Entity> found = fixture.ui.scene.FindEntity(guid);
        if (removal == Removal::DestroyTextComponent)
        {
            // 字が無くても、入力は続く。
            REQUIRE(found.has_value());
            CHECK(IsEditing(*found));
            fixture.CheckKey('B', false, false, false);
            continue;
        }
        if (found)
        {
            CHECK(!IsEditing(*found));
            CHECK(!WasSubmitted(*found));
        }
        CHECK(fixture.play_input.ui_keyboard.focused == Guid{});
        // 終えたフレームも全部のキーを隠す実装では、B が偽になる。
        fixture.CheckKey('B', true, true, false);
        // 入力中に押したキーは、離すまで隠す。
        fixture.CheckKey('A', false, false, false);
        fixture.KeyUp('A');
        fixture.CheckKey('A', false, false, false);
        fixture.KeyDown('A');
        fixture.CheckKey('A', true, true, false);
    }
}

TEST_CASE("ui input field: script write is not a user change")
{
    for (const bool is_editing : {false, true})
    {
        CAPTURE(is_editing);
        FieldFixture fixture;
        if (is_editing)
        {
            fixture.Click(150.0f);
        }
        fixture.RunScript([&fixture]() { fixture.GetField().text = "新しい"; });
        // 同じフレームに、新しい文字を並べる。
        REQUIRE(fixture.GetDraw().layout != nullptr);
        CHECK(fixture.GetDraw().layout->glyphs.size() == 3);
        CHECK(!WasChangedByUser(*fixture.field));
        fixture.RunFrame();
        CHECK(!WasChangedByUser(*fixture.field));
        CHECK(fixture.GetText() == "新しい");
        if (is_editing)
        {
            fixture.TypeText("X");
            CHECK(fixture.GetText() == "新しいX");
            CHECK(WasChangedByUser(*fixture.field));
        }
    }
}

TEST_CASE("ui input field: caret blinks with unscaled time")
{
    FieldFixture fixture;
    fixture.runner->GetGameClock().SetTimeScale(0.0f);
    fixture.Press(150.0f);
    CHECK(fixture.GetDraw().caret.has_value());
    // 0.5 秒出し、0.5 秒消す。1 フレームは 0.125 秒。
    for (uint32_t frame = 1; frame <= 8; ++frame)
    {
        CAPTURE(frame);
        fixture.RunFrame();
        const bool is_shown = frame <= 3 || frame == 8;
        CHECK(fixture.GetDraw().caret.has_value() == is_shown);
    }
}

TEST_CASE("ui input field: changes restart the blink")
{
    enum class Change
    {
        MoveRight,
        Delete,
        SelectAll,
        Nothing,
    };
    for (const Change change : {Change::MoveRight, Change::Delete, Change::SelectAll, Change::Nothing})
    {
        CAPTURE(static_cast<int>(change));
        FieldFixture fixture;
        fixture.Click(150.0f);
        fixture.Type(KEY_HOME);
        fixture.RunFrames(4);
        REQUIRE(!fixture.GetDraw().caret.has_value());
        switch (change)
        {
        case Change::MoveRight:
            fixture.Type(KEY_RIGHT);
            break;
        case Change::Delete:
            // カーソルは 0 のまま。文字を見ない実装では、消えたままになる。
            fixture.Type(KEY_DELETE);
            break;
        case Change::SelectAll:
            fixture.Type(KEY_END);
            fixture.RunFrames(4);
            REQUIRE(!fixture.GetDraw().caret.has_value());
            // カーソルは終わりのまま。選択を見ない実装では、消えたままになる。
            fixture.TypeWithControl('A');
            break;
        case Change::Nothing:
            fixture.RunFrame();
            break;
        }
        CHECK(fixture.GetDraw().caret.has_value() == (change != Change::Nothing));
    }
}

TEST_CASE("ui input field: layout is rebuilt only when needed")
{
    struct Case
    {
        const char* name;
        std::function<void(FieldFixture&)> change;
        bool rebuilds;
    };
    const auto text_of = [](FieldFixture& fixture) -> Text& { return fixture.GetTextEntity().Get<Text>(); };
    const auto rect_of = [](FieldFixture& fixture) -> RectTransform& { return fixture.field->Get<RectTransform>(); };
    const Case cases[] = {
        {"nothing", [](FieldFixture&) {}, false},
        {"color", [&](FieldFixture& fixture) { text_of(fixture).color = {0.5f, 0.5f, 0.5f, 1.0f}; }, false},
        {"position", [&](FieldFixture& fixture) { rect_of(fixture).anchored_position.x += 5.0f; }, false},
        {"text", [](FieldFixture& fixture) { fixture.GetField().text = "x"; }, true},
        {"content type", [](FieldFixture& fixture) { fixture.GetField().content_type = InputContentType::Password; },
         true},
        {"line type", [](FieldFixture& fixture) { fixture.GetField().line_type = InputLineType::MultiLine; }, true},
        {"font size", [&](FieldFixture& fixture) { text_of(fixture).font_size = 21.0f; }, true},
        {"horizontal",
         [&](FieldFixture& fixture) { text_of(fixture).horizontal_alignment = TextHorizontalAlignment::Center; }, true},
        {"vertical", [&](FieldFixture& fixture) { text_of(fixture).vertical_alignment = TextVerticalAlignment::Top; },
         true},
        {"line spacing", [&](FieldFixture& fixture) { text_of(fixture).line_spacing = 1.5f; }, true},
        {"width", [&](FieldFixture& fixture) { rect_of(fixture).size_delta.x = 210.0f; }, true},
        {"height", [&](FieldFixture& fixture) { rect_of(fixture).size_delta.y = 40.0f; }, true},
    };
    for (const Case& item : cases)
    {
        CAPTURE(item.name);
        FieldFixture fixture;
        // 前の並びを持ったままにする。放すと、新しい並びが同じ番地に作られることがある。
        const std::shared_ptr<const SDEngine::Asset::TextLayoutResult> before = fixture.GetDraw().layout;
        REQUIRE(before != nullptr);
        item.change(fixture);
        fixture.RunFrame();
        CHECK((fixture.GetDraw().layout != before) == item.rebuilds);
    }
}

TEST_CASE("ui input field: steady frames do not allocate")
{
    enum class Scene
    {
        Idle,
        Editing,
        Selection,
        Password,
    };
    for (const Scene scene : {Scene::Idle, Scene::Editing, Scene::Selection, Scene::Password})
    {
        CAPTURE(static_cast<int>(scene));
        FieldFixture fixture(
            {.content_type = scene == Scene::Password ? InputContentType::Password : InputContentType::Standard});
        if (scene != Scene::Idle)
        {
            fixture.Click(150.0f);
        }
        if (scene == Scene::Selection)
        {
            fixture.TypeWithControl('A');
        }
        fixture.RunFrames(3);
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        // 点滅をまたぐ。
        fixture.RunFrames(8);
        CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
    }
}

TEST_CASE("ui input field: password shows bullets")
{
    FieldFixture fixture({.text = "田中", .content_type = InputContentType::Password});
    const uint32_t bullet = fixture.fonts.Resolve(SDEngine::AssetRef{})->GetGlyphIndex(U'●');
    REQUIRE(bullet != 0);
    const UiInputFieldDraw& draw = fixture.GetDraw();
    REQUIRE(draw.layout != nullptr);
    REQUIRE(draw.layout->glyphs.size() == 2);
    CHECK(draw.layout->glyphs[0].glyph_index == bullet);
    CHECK(draw.layout->glyphs[1].glyph_index == bullet);
    // Text のコンポーネントには書かない。
    CHECK(fixture.GetTextEntity().Read<Text>().text.empty());
    fixture.Press(121.0f);
    CHECK(fixture.GetCaret().offset == 3);
}

TEST_CASE("ui input field: password positions follow the original text")
{
    {
        FieldFixture fixture({.text = "ab", .content_type = InputContentType::Password});
        // 伏せた文字の位置のままにする実装では、2 になる。
        fixture.Press(121.0f);
        CHECK(fixture.GetCaret().offset == 1);
        fixture.Release();
        fixture.Type(KEY_END);
        CHECK(fixture.GetCaret().offset == 2);
        CHECK(IsNear(fixture.GetCaretX(), 40.0f));
    }
    {
        FieldFixture fixture({.text = "a𠮷b", .content_type = InputContentType::Password});
        fixture.Press(121.0f);
        CHECK(fixture.GetCaret().offset == 1);
    }
    FieldFixture fixture({.text = "a𠮷b", .content_type = InputContentType::Password});
    fixture.Press(141.0f);
    CHECK(fixture.GetCaret().offset == 5);
    fixture.Move(161.0f);
    CheckRange(fixture.GetSelection(), {5, 6});
    const UiInputFieldDraw& draw = fixture.GetDraw();
    REQUIRE(draw.selections.size() == 1);
    CHECK(IsNear(draw.selections[0].min.x - draw.clip.min.x, 40.0f));
    CHECK(IsNear(draw.selections[0].size.x, 20.0f));
}

TEST_CASE("ui input field: wrapped password positions follow the original text")
{
    FieldOptions options = MakeWrappedOptions("abcde");
    options.content_type = InputContentType::Password;
    {
        FieldFixture fixture(options);
        // stops の添字で直す実装では 4、直さない実装では 5 になる。
        fixture.Press(166.0f, 140.0f);
        CHECK(fixture.GetCaret() == TextCaretPosition{.offset = 3, .at_line_end = false});
    }
    FieldFixture fixture(options);
    fixture.Press(234.0f, 110.0f);
    CHECK(fixture.GetCaret() == TextCaretPosition{.offset = 3, .at_line_end = true});
}

TEST_CASE("ui input field: content type drops text")
{
    FieldFixture fixture({.text = "12", .content_type = InputContentType::Integer});
    fixture.Click(290.0f);
    fixture.TypeText("３");
    CHECK(fixture.GetText() == "12");
    // 落ちた文字では、変わったことにしない。
    CHECK(!WasChangedByUser(*fixture.field));
    fixture.TypeText("あ3い");
    CHECK(fixture.GetText() == "123");
    CHECK(WasChangedByUser(*fixture.field));
}

TEST_CASE("ui input field: rules follow the component while editing")
{
    FieldFixture fixture;
    fixture.clipboard = "前";
    fixture.Click(150.0f);
    fixture.Type(KEY_END);
    // 入力を始めたときに 1 回だけ規則を渡す実装では、「あい」が両方入る。
    fixture.RunScript([&fixture]() { fixture.GetField().character_limit = 6; });
    fixture.TypeText("あい");
    CHECK(fixture.GetText() == "田中一二三あ");
    fixture.RunScript([&fixture]() {
        fixture.GetField().character_limit = 0;
        fixture.GetField().read_only = true;
    });
    fixture.TypeText("う");
    CHECK(fixture.GetText() == "田中一二三あ");
    fixture.RunScript([&fixture]() {
        fixture.GetField().read_only = false;
        fixture.GetField().line_type = InputLineType::MultiLine;
    });
    fixture.Type(KEY_ENTER);
    CHECK(fixture.GetText() == "田中一二三あ\n");
    CHECK(IsEditing(*fixture.field));
    fixture.RunScript([&fixture]() { fixture.GetField().content_type = InputContentType::Password; });
    fixture.TypeWithControl('A');
    fixture.TypeWithControl('C');
    CHECK(fixture.clipboard == "前");
}

TEST_CASE("ui input field: shortcuts use the clipboard")
{
    FieldFixture fixture;
    fixture.Click(150.0f);
    fixture.TypeWithControl('A');
    CheckRange(fixture.GetSelection(), {0, 15});
    fixture.TypeWithControl('C');
    CHECK(fixture.clipboard == DEFAULT_TEXT);
    CHECK(fixture.GetText() == DEFAULT_TEXT);
    fixture.clipboard.clear();
    fixture.TypeWithControl('X');
    CHECK(fixture.clipboard == DEFAULT_TEXT);
    CHECK(fixture.GetText().empty());
    fixture.TypeWithControl('V');
    CHECK(fixture.GetText() == DEFAULT_TEXT);
    fixture.TypeWithControl('Z');
    CHECK(fixture.GetText().empty());
    fixture.TypeWithControl('Y');
    CHECK(fixture.GetText() == DEFAULT_TEXT);
    // Ctrl の付いた、表に無いキーと、Alt の付いたキーは使わない。
    fixture.TypeWithControl(KEY_BACKSPACE);
    fixture.Send({{.type = InputEventType::KeyDown, .key = KEY_BACKSPACE, .alt = true},
                  {.type = InputEventType::KeyUp, .key = KEY_BACKSPACE}});
    CHECK(fixture.GetText() == DEFAULT_TEXT);
}

TEST_CASE("ui input field: refused copy keeps the clipboard")
{
    SUBCASE("password")
    {
        FieldFixture fixture({.content_type = InputContentType::Password});
        fixture.clipboard = "前";
        fixture.Click(150.0f);
        fixture.TypeWithControl('A');
        fixture.TypeWithControl('C');
        fixture.TypeWithControl('X');
        CHECK(fixture.clipboard == "前");
        CHECK(fixture.GetText() == DEFAULT_TEXT);
    }
    SUBCASE("read only")
    {
        FieldFixture fixture({.read_only = true});
        fixture.clipboard = "前";
        fixture.Click(150.0f);
        fixture.TypeWithControl('A');
        fixture.TypeWithControl('X');
        CHECK(fixture.clipboard == "前");
        CHECK(fixture.GetText() == DEFAULT_TEXT);
    }
    SUBCASE("no selection")
    {
        // 空の文字列をクリップボードに書く実装では、変数が空になる。
        FieldFixture fixture;
        fixture.clipboard = "前";
        fixture.Click(150.0f);
        fixture.Type(KEY_END);
        fixture.TypeWithControl('C');
        fixture.TypeWithControl('X');
        CHECK(fixture.clipboard == "前");
        CHECK(fixture.GetText() == DEFAULT_TEXT);
    }
}

TEST_CASE("ui input field: held backspace repeats")
{
    FieldFixture fixture;
    fixture.Click(290.0f);
    fixture.Send({{.type = InputEventType::KeyDown, .key = KEY_BACKSPACE},
                  {.type = InputEventType::KeyRepeat, .key = KEY_BACKSPACE},
                  {.type = InputEventType::KeyRepeat, .key = KEY_BACKSPACE}});
    CHECK(fixture.GetText() == "田中");
    CHECK(WasChangedByUser(*fixture.field));
}

TEST_CASE("ui input field: read only")
{
    FieldFixture fixture({.read_only = true});
    fixture.Click(150.0f);
    // 選択とコピーのために、入力は始める。
    REQUIRE(IsEditing(*fixture.field));
    fixture.TypeText("X");
    CHECK(fixture.GetText() == DEFAULT_TEXT);
    fixture.TypeWithControl('A');
    fixture.TypeWithControl('C');
    CHECK(fixture.clipboard == DEFAULT_TEXT);
    fixture.KeyDown('Q');
    fixture.CheckKey('Q', false, false, false);
}

TEST_CASE("ui input field: stop ends editing")
{
    FieldFixture fixture;
    fixture.Click(150.0f);
    REQUIRE(IsEditing(*fixture.field));
    fixture.controller.SetState(PlayState::Stopped);
    fixture.RunFrame();
    CHECK(!IsEditing(*fixture.field));
    CHECK(!WasSubmitted(*fixture.field));
    CHECK(fixture.play_input.ui_keyboard.focused == Guid{});
    fixture.controller.SetState(PlayState::Playing);
    fixture.RunFrame();
    CHECK(!IsEditing(*fixture.field));
    CHECK(!WasSubmitted(*fixture.field));
}

TEST_CASE("ui input field: missing references")
{
    for (const Guid& reference : {Guid{}, TestGuid(9999)})
    {
        FieldFixture fixture({.text_component = reference});
        fixture.GetField().placeholder = {reference};
        fixture.RunFrame();
        fixture.Click(150.0f);
        REQUIRE(IsEditing(*fixture.field));
        fixture.TypeText("X");
        CHECK(fixture.GetText() == std::string(DEFAULT_TEXT) + "X");
        fixture.KeyDown(KEY_ENTER);
        CHECK(WasSubmitted(*fixture.field));
    }
}

TEST_CASE("ui input field: source components are unchanged")
{
    FieldFixture fixture({.text = "一二三四五六七八九十百千"});
    const Text text_before = fixture.GetTextEntity().Read<Text>();
    const RectTransform rect_before = fixture.GetTextEntity().Read<RectTransform>();
    fixture.Click(150.0f);
    fixture.Type(KEY_END);
    fixture.TypeText("X");
    fixture.TypeWithControl('A');
    const Text& text = fixture.GetTextEntity().Read<Text>();
    CHECK(text.text == text_before.text);
    CHECK(text.wrap == text_before.wrap);
    CHECK(text.overflow == text_before.overflow);
    CHECK(text.color == text_before.color);
    const RectTransform& rect = fixture.GetTextEntity().Read<RectTransform>();
    CHECK(rect.anchor_min == rect_before.anchor_min);
    CHECK(rect.anchor_max == rect_before.anchor_max);
    CHECK(rect.anchored_position == rect_before.anchored_position);
    CHECK(rect.size_delta == rect_before.size_delta);
    CHECK(rect.pivot == rect_before.pivot);
}

TEST_CASE("ui input field: fields round trip")
{
    SDEngine::Scene::Scene scene;
    const Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "field"});
    entity.Add(SDEngine::Scene::Transform{});
    entity.Add(RectTransform{});
    InputField field;
    field.enabled = false;
    field.interactable = false;
    field.target_graphic = {guid};
    field.normal_color = {0.125f, 0.25f, 0.375f, 0.5f};
    field.highlighted_color = {0.25f, 0.375f, 0.5f, 0.625f};
    field.pressed_color = {0.375f, 0.5f, 0.625f, 0.75f};
    field.disabled_color = {0.5f, 0.625f, 0.75f, 0.875f};
    field.fade_duration = 0.25f;
    field.text = "一\n二";
    field.text_component = {guid};
    field.placeholder = {guid};
    field.character_limit = 5;
    field.content_type = InputContentType::Password;
    field.line_type = InputLineType::MultiLine;
    field.read_only = true;
    entity.Add(field);

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    // 項目を登録し忘れると、名前が出ない。
    for (const char* name : {"--- !u!114 ", "m_TypeName: \"InputField\"", "m_TextComponent:", "m_Placeholder:",
                             "m_Text:", "m_CharacterLimit: 5", "m_ContentType: 7", "m_LineType: 2", "m_ReadOnly: 1"})
    {
        CAPTURE(name);
        CHECK(text->find(name) != std::string::npos);
    }

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto loaded_entity = loaded.FindEntity(guid);
    REQUIRE(loaded_entity.has_value());
    REQUIRE(loaded_entity->Has<InputField>());
    const InputField& read = loaded_entity->Read<InputField>();
    CHECK(read.enabled == field.enabled);
    CHECK(read.interactable == field.interactable);
    CHECK(read.target_graphic == field.target_graphic);
    CHECK(read.normal_color == field.normal_color);
    CHECK(read.highlighted_color == field.highlighted_color);
    CHECK(read.pressed_color == field.pressed_color);
    CHECK(read.disabled_color == field.disabled_color);
    CHECK(read.fade_duration == field.fade_duration);
    CHECK(read.text == field.text);
    CHECK(read.text_component == field.text_component);
    CHECK(read.placeholder == field.placeholder);
    CHECK(read.character_limit == field.character_limit);
    CHECK(read.content_type == field.content_type);
    CHECK(read.line_type == field.line_type);
    CHECK(read.read_only == field.read_only);
}

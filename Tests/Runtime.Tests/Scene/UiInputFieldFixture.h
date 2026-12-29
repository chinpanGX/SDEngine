#pragma once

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

// Input Field のテストが共通で使う準備。
namespace SDEngine::Tests::InputFieldFixtures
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

        // カーソルの左端。Text Component の四角の左からの距離（ずらしたあと）。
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
    inline void CheckRange(TextRange value, TextRange expected)
    {
        CHECK(value.begin == expected.begin);
        CHECK(value.end == expected.end);
    }

    inline bool IsNear(float value, float expected)
    {
        return std::abs(value - expected) <= TOLERANCE;
    }

    // 折り返す欄。左端は px の 165、上端は px の 100。
    inline FieldOptions MakeWrappedOptions(std::string text)
    {
        return {.text = std::move(text),
                .size = {70.0f, 100.0f},
                .line_type = InputLineType::MultiLine,
                .vertical = TextVerticalAlignment::Top};
    }
}

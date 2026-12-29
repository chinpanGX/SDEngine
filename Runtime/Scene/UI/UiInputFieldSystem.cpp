#include "pch.h"
#include "Scene/UI/UiInputFieldSystem.h"

#include <cmath>
#include <limits>
#include <string>

#include "Asset/Font/TextLayout.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiInputFieldDraw.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr float DOUBLE_CLICK_SECONDS = 0.5f;
        // 画面の px。縦と横を別々に比べる。
        constexpr float DOUBLE_CLICK_DISTANCE = 4.0f;

        // Windows の仮想キーコード。
        constexpr int32_t KEY_BACKSPACE = 0x08;
        constexpr int32_t KEY_ENTER = 0x0D;
        constexpr int32_t KEY_ESCAPE = 0x1B;
        constexpr int32_t KEY_END = 0x23;
        constexpr int32_t KEY_HOME = 0x24;
        constexpr int32_t KEY_LEFT = 0x25;
        constexpr int32_t KEY_UP = 0x26;
        constexpr int32_t KEY_RIGHT = 0x27;
        constexpr int32_t KEY_DOWN = 0x28;
        constexpr int32_t KEY_DELETE = 0x2E;

        [[nodiscard]] bool IsUsable(Entity entity)
        {
            if (!entity.Has<InputField>() || !entity.Has<InputFieldState>())
            {
                return false;
            }
            const InputField& field = entity.Read<InputField>();
            return field.enabled && field.interactable;
        }

        // 入力を続けられる部品。配置も見るのは、同じシーンを読み直したときに、同じ GUID の別の部品を
        // 入力中とみなさないため。visible は、前のフレームの配置の値。
        [[nodiscard]] std::optional<Entity> FindEditing(Scene& scene, const Guid& guid)
        {
            const std::optional<Entity> entity = scene.FindEntity(guid);
            const bool is_editing = entity && IsUsable(*entity) && entity->Read<InputFieldState>().is_editing &&
                                    entity->Has<UiLayoutResult>() && entity->Read<UiLayoutResult>().visible;
            return is_editing ? entity : std::nullopt;
        }

        void EndAll(Scene& scene)
        {
            scene.ForEach<InputFieldState>([](Entity entity) {
                if (entity.Read<InputFieldState>().is_editing)
                {
                    entity.Get<InputFieldState>().is_editing = false;
                }
            });
        }

        void Finish(Entity entity, UiKeyboard& keyboard, bool is_submitted)
        {
            InputFieldState& state = entity.Get<InputFieldState>();
            state.is_editing = false;
            state.is_submitted = is_submitted;
            state.is_word_press = false;
            keyboard.focused = Guid{};
        }

        // 前のフレームの字の並び。Text Component か並びが無ければ、空の並び。
        [[nodiscard]] const Asset::TextCaretMap& FindCaretMap(Scene& scene, const InputField& field)
        {
            static const Asset::TextCaretMap empty;
            const std::optional<Entity> text = scene.FindEntity(field.text_component.guid);
            if (!text || !text->Has<UiInputFieldDraw>() || !text->Read<UiInputFieldDraw>().layout)
            {
                return empty;
            }
            return text->Read<UiInputFieldDraw>().layout->carets;
        }

        // 字の並びの座標（Text Component の四角の左下が原点）でのマウスの位置。並びが無ければ空。
        [[nodiscard]] std::optional<Float2> FindLayoutPoint(Scene& scene, const InputField& field,
                                                            Vector2 screen_position)
        {
            const std::optional<Entity> text = scene.FindEntity(field.text_component.guid);
            if (!text || !text->Has<UiInputFieldDraw>() || !text->Has<UiLayoutResult>())
            {
                return std::nullopt;
            }
            const UiInputFieldDraw& draw = text->Read<UiInputFieldDraw>();
            if (!draw.layout || draw.layout->carets.lines.empty())
            {
                return std::nullopt;
            }
            const UiLayoutResult& layout = text->Read<UiLayoutResult>();
            const std::optional<Vector2> local = ScreenToLocal(layout, screen_position, scene.GetUiScreenSize());
            if (!local)
            {
                return std::nullopt;
            }
            return Float2{.x = local->x - layout.rect.min.x - draw.offset.x,
                          .y = local->y - layout.rect.min.y - draw.offset.y};
        }

        void Press(Scene& scene, Entity entity, UiKeyboard& keyboard, const UiPointer& pointer)
        {
            const InputField& field = entity.Read<InputField>();
            InputFieldState& state = entity.Get<InputFieldState>();
            if (!state.is_editing)
            {
                state.is_editing = true;
                state.original_text = field.text;
                state.editor.Reset(field.text);
                keyboard.focused = entity.GetGuid();
            }
            const bool is_double_click =
                state.seconds_since_press <= DOUBLE_CLICK_SECONDS &&
                std::abs(pointer.screen_position.x - state.press_position.x) <= DOUBLE_CLICK_DISTANCE &&
                std::abs(pointer.screen_position.y - state.press_position.y) <= DOUBLE_CLICK_DISTANCE;
            state.press_position = pointer.screen_position;
            // 3 回目の押しを、2 回目との組にしない。
            state.seconds_since_press = is_double_click ? std::numeric_limits<float>::infinity() : 0.0f;
            state.is_word_press = false;

            const std::optional<Float2> point = FindLayoutPoint(scene, field, pointer.screen_position);
            if (!point)
            {
                state.editor.MoveTo({.offset = static_cast<uint32_t>(state.editor.GetText().size())}, false);
                return;
            }
            const Asset::TextCaretMap& map = FindCaretMap(scene, field);
            if (is_double_click)
            {
                // 一番近い字の間で語を探すと、語の最後の字の右半分で、次の語を選んでしまう。
                state.editor.SelectWord(Asset::FindCharacterAt(map, *point));
                state.is_word_press = true;
                return;
            }
            state.editor.MoveTo(Asset::FindNearestCaret(map, *point), false);
        }

        void Drag(Scene& scene, Entity entity, const UiPointer& pointer)
        {
            const InputField& field = entity.Read<InputField>();
            if (entity.Read<InputFieldState>().is_word_press)
            {
                return;
            }
            if (const std::optional<Float2> point = FindLayoutPoint(scene, field, pointer.screen_position))
            {
                entity.Get<InputFieldState>().editor.MoveTo(Asset::FindNearestCaret(FindCaretMap(scene, field), *point),
                                                            true);
            }
        }

        void HandleShortcut(TextEditor& editor, const InputEvent& event, const PlayInput& input)
        {
            switch (event.key)
            {
            case 'A':
                editor.SelectAll();
                break;
            case 'C':
            case 'X': {
                // コピーできないときと、選択が無いときは、クリップボードの前の中身を残す。
                const std::string copied = event.key == 'C' ? editor.Copy() : editor.Cut();
                if (!copied.empty() && input.write_clipboard)
                {
                    input.write_clipboard(copied);
                }
                break;
            }
            case 'V':
                if (input.read_clipboard)
                {
                    editor.Insert(input.read_clipboard());
                }
                break;
            case 'Z':
                editor.Undo();
                break;
            case 'Y':
                editor.Redo();
                break;
            default:
                break;
            }
        }

        // 入力を終えたら偽。
        [[nodiscard]] bool HandleKey(Scene& scene, Entity entity, const InputEvent& event, PlayInput& input)
        {
            const InputField& field = entity.Read<InputField>();
            InputFieldState& state = entity.Get<InputFieldState>();
            TextEditor& editor = state.editor;
            const bool is_repeat = event.type == InputEventType::KeyRepeat;
            if (event.alt)
            {
                return true;
            }
            if (event.ctrl)
            {
                if (!is_repeat)
                {
                    HandleShortcut(editor, event, input);
                }
                return true;
            }
            const Asset::TextCaretMap& map = FindCaretMap(scene, field);
            switch (event.key)
            {
            case KEY_BACKSPACE:
                editor.DeleteBackward();
                break;
            case KEY_DELETE:
                editor.DeleteForward();
                break;
            case KEY_LEFT:
                editor.MoveLeft(event.shift);
                break;
            case KEY_RIGHT:
                editor.MoveRight(event.shift);
                break;
            case KEY_UP:
                editor.MoveVertical(map, -1, event.shift);
                break;
            case KEY_DOWN:
                editor.MoveVertical(map, 1, event.shift);
                break;
            case KEY_HOME:
                editor.MoveToLineStart(map, event.shift);
                break;
            case KEY_END:
                editor.MoveToLineEnd(map, event.shift);
                break;
            case KEY_ENTER:
                if (is_repeat)
                {
                    break;
                }
                if (field.line_type == InputLineType::MultiLine)
                {
                    editor.Insert("\n");
                    break;
                }
                Finish(entity, input.ui_keyboard, true);
                return false;
            case KEY_ESCAPE:
                if (is_repeat)
                {
                    break;
                }
                editor.Reset(state.original_text);
                Finish(entity, input.ui_keyboard, false);
                return false;
            default:
                break;
            }
            return true;
        }

        void HandleEvents(Scene& scene, Entity entity, PlayInput& input)
        {
            for (const InputEvent& event : input.text_events)
            {
                if (event.type == InputEventType::Text)
                {
                    entity.Get<InputFieldState>().editor.Insert(event.text);
                }
                else if ((event.type == InputEventType::KeyDown || event.type == InputEventType::KeyRepeat) &&
                         !HandleKey(scene, entity, event, input))
                {
                    // 終えたあとのキーは、次の欄にも渡さない。
                    return;
                }
            }
        }

        // 編集した文字を部品に写す。規則で全部の文字が落ちたときは、変わらないので印も立てない。
        void WriteText(Entity entity)
        {
            if (!entity.Has<InputField>() || !entity.Has<InputFieldState>())
            {
                return;
            }
            const std::string& edited = entity.Read<InputFieldState>().editor.GetText();
            if (edited == entity.Read<InputField>().text)
            {
                return;
            }
            entity.Get<InputField>().text = edited;
            if (entity.Has<SelectableState>())
            {
                entity.Get<SelectableState>().is_changed_by_user = true;
            }
        }
    }

    SDENGINE_SYSTEM(UiInputFieldSystem, FrameTiming::Initialization, .after = {"UiSelectableSystem"},
                    .run_mode = SystemRunMode::Always, .runs_first = true)

    void UiInputFieldSystem::SyncStates(Scene& scene, float unscaled_delta_seconds)
    {
        // 回している途中で付け外しすると並びが変わるので、集めてから変える。
        this->changed.clear();
        scene.ForEach<InputFieldState>([this](Entity entity) {
            if (!entity.Has<InputField>())
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Remove<InputFieldState>();
        }
        this->changed.clear();
        scene.ForEach<InputField>([this](Entity entity) {
            if (!entity.Has<InputFieldState>())
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Add(InputFieldState{});
        }

        scene.ForEach<InputField>([unscaled_delta_seconds](Entity entity) {
            const InputField& field = entity.Read<InputField>();
            InputFieldState& state = entity.Get<InputFieldState>();
            state.is_submitted = false;
            state.seconds_since_press += unscaled_delta_seconds;
            // 毎フレーム渡すので、入力中にスクリプトが変えた規則は、次の入力から効く。
            state.editor.SetRules({.character_limit = field.character_limit,
                                   .content_type = field.content_type,
                                   .line_type = field.line_type,
                                   .read_only = field.read_only});
            // 違っていれば、スクリプトが書き換えた。操作ではないので、変わった印は立てない。
            if (field.text != state.editor.GetText())
            {
                state.editor.Reset(field.text);
            }
        });
    }

    void UiInputFieldSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        this->SyncStates(scene, context.time.unscaled_delta_seconds);
        if (context.play_input == nullptr)
        {
            EndAll(scene);
            return;
        }
        PlayInput& input = *context.play_input;
        UiKeyboard& keyboard = input.ui_keyboard;
        if (GetUiPlayMode(context) == UiPlayMode::Stopped)
        {
            EndAll(scene);
            keyboard = {};
            return;
        }
        if (!input.readable)
        {
            // フォーカスを失うと押したままのキーは続かないので、戻るときのキーを隠さないように消す。
            if (!input.has_focus)
            {
                keyboard.captured.Clear();
            }
            return;
        }

        std::optional<Entity> focused = FindEditing(scene, keyboard.focused);
        if (!focused && keyboard.focused != Guid{})
        {
            const std::optional<Entity> lost = scene.FindEntity(keyboard.focused);
            if (lost && lost->Has<InputFieldState>())
            {
                lost->Get<InputFieldState>().is_editing = false;
            }
            keyboard.focused = Guid{};
        }
        // ここで終えただけのフレームは、キーを欄が使わないので、隠さない。
        const bool was_editing = focused.has_value();

        const UiPointer& pointer = input.ui_pointer;
        const Guid pressed = pointer.has_press_started ? pointer.active_selectable : Guid{};
        if (focused && pointer.left_pressed && pressed != keyboard.focused)
        {
            Finish(*focused, keyboard, true);
            focused.reset();
        }
        if (pointer.has_press_started)
        {
            const std::optional<Entity> target = scene.FindEntity(pressed);
            if (target && IsUsable(*target))
            {
                Press(scene, *target, keyboard, pointer);
                focused = target;
            }
        }
        else if (focused && pointer.left_down && pointer.pressed_selectable == keyboard.focused)
        {
            Drag(scene, *focused, pointer);
        }
        if (focused && !pointer.left_down && focused->Read<InputFieldState>().is_word_press)
        {
            focused->Get<InputFieldState>().is_word_press = false;
        }

        if (focused)
        {
            HandleEvents(scene, *focused, input);
            WriteText(*focused);
        }
        HideKeyboard(input, was_editing || keyboard.focused != Guid{}, context.time.delta_seconds);
    }
}

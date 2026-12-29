#include "pch.h"
#include "Scene/UI/UiInputFieldSystem.h"

#include <algorithm>
#include <cmath>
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

        void ClearComposition(InputFieldState& state) noexcept
        {
            state.composition.clear();
            state.composition_cursor = 0;
            state.composition_target = {};
        }

        // 窓に、変換中の文字を捨てさせる。捨てる前に窓が確定した文字は、古い番号で届くので、入らない。
        void CancelWindowComposition(PlayInput& input) noexcept
        {
            ++input.text_input_request.generation;
        }

        void EndAll(Scene& scene)
        {
            scene.ForEach<InputFieldState>([](Entity entity) {
                const InputFieldState& state = entity.Read<InputFieldState>();
                if (state.is_editing || !state.composition.empty() || state.is_change_pending)
                {
                    InputFieldState& writable = entity.Get<InputFieldState>();
                    writable.is_editing = false;
                    writable.is_change_pending = false;
                    ClearComposition(writable);
                }
            });
        }

        // 変換中でなくても、窓の変換を捨てさせる。部品が消えたときは、変換中だったかを調べられないので、
        // 入力を終えるときは、いつも同じにする。
        void Finish(Entity entity, PlayInput& input, bool is_submitted)
        {
            InputFieldState& state = entity.Get<InputFieldState>();
            state.is_editing = false;
            state.is_submitted = is_submitted;
            state.is_word_press = false;
            ClearComposition(state);
            input.ui_keyboard.focused = Guid{};
            CancelWindowComposition(input);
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

        // 変換中の文字を入れる前の並び（選択の前 + 変換中の文字 + 選択の後ろ）の位置を、入れたあとの
        // 文字列の位置に直す。
        struct CompositionRemap
        {
            // 選択の頭。
            uint32_t begin = 0;
            // 変換中の文字の長さ。
            uint32_t composed = 0;
            // 入れたあとに、選択の頭と選択の後ろの間にある長さ。全部の文字が落ちたら、選択の長さ。
            uint32_t inserted = 0;

            [[nodiscard]] uint32_t Map(uint32_t offset) const noexcept
            {
                if (offset <= this->begin)
                {
                    return offset;
                }
                if (offset < this->begin + this->composed)
                {
                    return this->inserted == this->composed ? offset : this->begin + this->inserted;
                }
                return offset - this->composed + this->inserted;
            }
        };

        void Press(Scene& scene, Entity entity, PlayInput& input)
        {
            const UiPointer& pointer = input.ui_pointer;
            const InputField& field = entity.Read<InputField>();
            InputFieldState& state = entity.Get<InputFieldState>();
            if (!state.is_editing)
            {
                state.is_editing = true;
                // 入力を終えると選択が消えるので、入力を始める押しを 3 回目として扱わない。
                if (state.press_count >= 2)
                {
                    state.press_count = 0;
                }
                state.original_text = field.text;
                state.editor.Reset(field.text);
                input.ui_keyboard.focused = entity.GetGuid();
            }
            // 押した位置は、前のフレームの並びの位置で求まる。変換中の文字を入れると、文字列の位置とずれる。
            CompositionRemap remap;
            if (!state.composition.empty())
            {
                const TextRange selection = state.editor.GetSelection();
                const size_t outside = state.editor.GetText().size() - (selection.end - selection.begin);
                remap.begin = selection.begin;
                remap.composed = static_cast<uint32_t>(state.composition.size());
                state.editor.Insert(state.composition);
                remap.inserted = static_cast<uint32_t>(state.editor.GetText().size() - outside);
                ClearComposition(state);
                CancelWindowComposition(input);
            }
            const bool is_chained =
                state.seconds_since_press <= DOUBLE_CLICK_SECONDS &&
                std::abs(pointer.screen_position.x - state.press_position.x) <= DOUBLE_CLICK_DISTANCE &&
                std::abs(pointer.screen_position.y - state.press_position.y) <= DOUBLE_CLICK_DISTANCE;
            state.press_position = pointer.screen_position;
            state.seconds_since_press = 0.0f;
            state.press_count = is_chained ? state.press_count + 1 : 1;
            state.is_word_press = false;
            if (state.press_count >= 3)
            {
                const TextRange selection = state.editor.GetSelection();
                if (selection.begin != selection.end)
                {
                    // ダブルクリックに続く押しでは、選んだ語を残す。
                    state.is_word_press = true;
                    return;
                }
                // 選んだ語が入力で置き換わったあとは、残す選択が無いので、単独の押しにする。
                state.press_count = 1;
            }

            const std::optional<Float2> point = FindLayoutPoint(scene, field, pointer.screen_position);
            if (!point)
            {
                state.editor.MoveTo({.offset = static_cast<uint32_t>(state.editor.GetText().size())}, false);
                return;
            }
            const Asset::TextCaretMap& map = FindCaretMap(scene, field);
            if (state.press_count == 2)
            {
                // 一番近い字の間で語を探すと、語の最後の字の右半分で、次の語を選んでしまう。
                state.editor.SelectWord(remap.Map(Asset::FindCharacterAt(map, *point)));
                state.is_word_press = true;
                return;
            }
            Asset::TextCaretPosition position = Asset::FindNearestCaret(map, *point);
            position.offset = remap.Map(position.offset);
            // 落ちた文字があると折り返しが変わるので、前の行の終わりとは限らない。
            position.at_line_end = position.at_line_end && remap.inserted == remap.composed;
            state.editor.MoveTo(position, false);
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
                Finish(entity, input, true);
                return false;
            case KEY_ESCAPE:
                if (is_repeat)
                {
                    break;
                }
                editor.Reset(state.original_text);
                Finish(entity, input, false);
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
                // 入力の受け口が番号を比べるのは、このシステムが番号を増やす前。同じフレームに届いた、
                // 捨てた変換の文字は、ここで捨てる。キーボードの文字（番号 0）は残す。
                if (event.generation != 0 && event.generation != input.text_input_request.generation)
                {
                    continue;
                }
                InputFieldState& state = entity.Get<InputFieldState>();
                if (event.type == InputEventType::Text)
                {
                    state.editor.Insert(event.text);
                }
                else if (event.type == InputEventType::Composition)
                {
                    // Read Only では、確定しても入らないので、変換中の文字も出さない。
                    if (entity.Read<InputField>().read_only)
                    {
                        continue;
                    }
                    const auto size = static_cast<uint32_t>(event.text.size());
                    state.composition = event.text;
                    state.is_composition_received = true;
                    state.composition_cursor = std::min(event.composition_cursor, size);
                    state.composition_target = {.begin = std::min(event.composition_target_begin, size),
                                                .end = std::min(event.composition_target_end, size)};
                    if (size > 0)
                    {
                        // 並びの位置が文字列の位置とずれる。取り消したら選択を戻すので、離すまで、
                        // ドラッグで選択を変えない。
                        state.is_word_press = true;
                    }
                }
                else if (event.type == InputEventType::KeyDown || event.type == InputEventType::KeyRepeat)
                {
                    // 変換中のキーは、日本語入力だけが使う。
                    if (!state.composition.empty())
                    {
                        continue;
                    }
                    if (!HandleKey(scene, entity, event, input))
                    {
                        // 終えたあとのキーは、次の欄にも渡さない。
                        return;
                    }
                }
            }
        }

        // 編集した文字を部品に写す。写したら真。規則で全部の文字が落ちたときは、変わらないので印も立てない。
        bool WriteText(Entity entity, bool marks_change)
        {
            if (!entity.Has<InputField>() || !entity.Has<InputFieldState>())
            {
                return false;
            }
            const std::string& edited = entity.Read<InputFieldState>().editor.GetText();
            if (edited == entity.Read<InputField>().text)
            {
                return false;
            }
            entity.Get<InputField>().text = edited;
            if (marks_change && entity.Has<SelectableState>())
            {
                entity.Get<SelectableState>().is_changed_by_user = true;
            }
            return true;
        }

        // 入力を読めないフレーム（フォーカスが無い、一時停止）で、変換を片付ける。入力は終えない。
        void CleanUpUnreadable(Scene& scene, PlayInput& input, bool is_playing)
        {
            const std::optional<Entity> entity = scene.FindEntity(input.ui_keyboard.focused);
            if (!entity || !entity->Has<InputFieldState>() || entity->Read<InputFieldState>().composition.empty())
            {
                return;
            }
            CancelWindowComposition(input);
            InputFieldState& state = entity->Get<InputFieldState>();
            // 入力を続けられない部品と Read Only では、文字を変えない。入力を終えるのは、読めるフレームに戻ってから。
            if (!FindEditing(scene, input.ui_keyboard.focused) || entity->Read<InputField>().read_only)
            {
                ClearComposition(state);
                return;
            }
            state.editor.Insert(state.composition);
            ClearComposition(state);
            // 部品に写さないと、戻ったフレームで、スクリプトの書き換えとみなして消してしまう。
            if (!WriteText(*entity, false))
            {
                return;
            }
            if (!is_playing)
            {
                // 一時停止中はスクリプトが動かないので、再開するまで残す。
                state.is_change_pending = true;
            }
            else if (entity->Has<SelectableState>())
            {
                entity->Get<SelectableState>().is_changed_by_user = true;
            }
        }

        // Content Type は見ない。数や Password の欄でも、日本語入力を使える。
        void UpdateImeEnabled(Scene& scene, PlayInput& input)
        {
            const Guid& focused = input.ui_keyboard.focused;
            const std::optional<Entity> entity = focused != Guid{} ? scene.FindEntity(focused) : std::nullopt;
            input.text_input_request.ime_enabled =
                entity && entity->Has<InputField>() && !entity->Read<InputField>().read_only;
        }
    }

    SDENGINE_SYSTEM(UiInputFieldSystem, FrameTiming::Initialization, .after = {"UiSelectableSystem"},
                    .run_mode = SystemRunMode::Always, .runs_first = true)

    bool UiInputFieldSystem::SyncStates(Scene& scene, float unscaled_delta_seconds, bool is_playing)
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

        bool is_composition_dropped = false;
        scene.ForEach<InputField>([unscaled_delta_seconds, is_playing, &is_composition_dropped](Entity entity) {
            const InputField& field = entity.Read<InputField>();
            InputFieldState& state = entity.Get<InputFieldState>();
            state.is_submitted = false;
            if (state.is_change_pending && is_playing)
            {
                state.is_change_pending = false;
                if (entity.Has<SelectableState>())
                {
                    entity.Get<SelectableState>().is_changed_by_user = true;
                }
            }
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
                // 前の変換を、新しい文字に付けない。
                if (!state.composition.empty())
                {
                    ClearComposition(state);
                    is_composition_dropped = true;
                }
            }
        });
        return is_composition_dropped;
    }

    void UiInputFieldSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        const bool is_composition_dropped =
            this->SyncStates(scene, context.time.unscaled_delta_seconds, context.is_playing);
        if (context.play_input == nullptr)
        {
            EndAll(scene);
            return;
        }
        PlayInput& input = *context.play_input;
        UiKeyboard& keyboard = input.ui_keyboard;
        if (is_composition_dropped)
        {
            CancelWindowComposition(input);
        }
        if (GetUiPlayMode(context) == UiPlayMode::Stopped)
        {
            // 停止中に毎フレーム増やさないように、入力中だったときだけ捨てさせる。
            if (keyboard.focused != Guid{})
            {
                CancelWindowComposition(input);
            }
            EndAll(scene);
            keyboard = {};
            input.text_input_request.ime_enabled = false;
            return;
        }
        if (!input.readable)
        {
            // フォーカスを失うと押したままのキーは続かないので、戻るときのキーを隠さないように消す。
            if (!input.has_focus)
            {
                keyboard.captured.Clear();
            }
            CleanUpUnreadable(scene, input, context.is_playing);
            UpdateImeEnabled(scene, input);
            return;
        }

        std::optional<Entity> focused = FindEditing(scene, keyboard.focused);
        if (!focused && keyboard.focused != Guid{})
        {
            const std::optional<Entity> lost = scene.FindEntity(keyboard.focused);
            if (lost && lost->Has<InputFieldState>())
            {
                InputFieldState& state = lost->Get<InputFieldState>();
                state.is_editing = false;
                ClearComposition(state);
            }
            keyboard.focused = Guid{};
            CancelWindowComposition(input);
        }
        // Read Only では文字を変えないので、変わったときに変換中だった文字は捨てる。
        if (focused && focused->Read<InputField>().read_only && !focused->Read<InputFieldState>().composition.empty())
        {
            ClearComposition(focused->Get<InputFieldState>());
            CancelWindowComposition(input);
        }
        // ここで終えただけのフレームは、キーを欄が使わないので、隠さない。
        const bool was_editing = focused.has_value();

        const UiPointer& pointer = input.ui_pointer;
        const Guid pressed = pointer.has_press_started ? pointer.active_selectable : Guid{};
        if (focused && pointer.left_pressed && pressed != keyboard.focused)
        {
            // 欄の外を押したら、変換中の文字を今の形で入れてから確定する。
            if (!focused->Read<InputFieldState>().composition.empty())
            {
                InputFieldState& state = focused->Get<InputFieldState>();
                state.editor.Insert(state.composition);
            }
            WriteText(*focused, true);
            Finish(*focused, input, true);
            focused.reset();
        }
        if (pointer.has_press_started)
        {
            const std::optional<Entity> target = scene.FindEntity(pressed);
            if (target && IsUsable(*target))
            {
                Press(scene, *target, input);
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
            WriteText(*focused, true);
        }
        HideKeyboard(input, was_editing || keyboard.focused != Guid{}, context.time.delta_seconds);
        UpdateImeEnabled(scene, input);
    }
}

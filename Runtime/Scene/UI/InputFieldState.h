#pragma once

#include <limits>
#include <string>

#include "Core/Reflection/ValueTypes.h"
#include "Core/TextBoundary.h"
#include "Scene/Entity.h"
#include "Scene/UI/TextEditor.h"

namespace SDEngine::Scene
{
    // Input Field の状態（ランタイム専用。保存しない、エディタに送らない）。UiInputFieldSystem が付けて、消す。
    struct InputFieldState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        TextEditor editor;
        // 入力を始める前の文字。Escape で戻す。
        std::string original_text;
        bool is_editing = false;
        // このフレームに確定した。1 フレームだけ真。
        bool is_submitted = false;
        // 秒。Time Scale を掛けない。
        float blink_seconds = 0.0f;
        // 初めの押しをダブルクリックにしないために、初めは無限大にする。
        float seconds_since_press = std::numeric_limits<float>::infinity();
        Vector2 press_position;
        // 時間と距離の条件を満たして続いた押しの数。2 で語を選び、3 からは選択を変えない。
        uint32_t press_count = 0;
        // 語を選んだあと、離すまでドラッグで選択を変えない。
        bool is_word_press = false;
        // 日本語入力が変換している文字。確定するまで editor に入れない。空なら、変換していない。
        std::string composition;
        // composition のバイトの位置。
        uint32_t composition_cursor = 0;
        // 変換している文節。composition のバイトの位置。空なら、無い。
        TextRange composition_target;
        // 変換中の文字を受けた。文字とカーソルが前と同じでも、点滅を 0 秒に戻すために使う。並べる側が読んで消す。
        bool is_composition_received = false;
        // 一時停止中に文字が変わった。スクリプトが読めるように、再開したフレームで「変わった」にする。
        bool is_change_pending = false;
    };

    // 入力中か。部品でないエンティティでは偽（Entity::Read は、持っていないと止まるため）。
    // 変わったかは、WasChangedByUser で読む。読むシステムは、登録に .after = {"PlayInputSystem"} を付ける。
    [[nodiscard]] inline bool IsEditing(Entity entity)
    {
        return entity.IsValid() && entity.Has<InputFieldState>() && entity.Read<InputFieldState>().is_editing;
    }

    // このフレームに確定したか。Escape で終えたときは偽。
    [[nodiscard]] inline bool WasSubmitted(Entity entity)
    {
        return entity.IsValid() && entity.Has<InputFieldState>() && entity.Read<InputFieldState>().is_submitted;
    }
}

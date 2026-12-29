#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/InputCollector.h"
#include "Core/Math.h"
#include "Scene/InputAxisSettings.h"
#include "Scene/InputAxisState.h"
#include "Scene/PlayState.h"
#include "Scene/UI/UiKeyboard.h"
#include "Scene/UI/UiPointer.h"

namespace SDEngine::Scene
{
    inline constexpr size_t GAMEPAD_COUNT = 4;
    // XInput の項目の並び（左トリガー、右トリガー、左スティックの左右、上下、右スティックの左右、上下）。
    inline constexpr size_t GAMEPAD_AXIS_COUNT = 6;

    // ゲームパッド 1 台の状態。スティックは -1〜1（上と右が正）、トリガーは 0〜1。
    struct GamepadState
    {
        // XInput の wButtons と同じビットの並び。
        uint16_t buttons = 0;
        std::array<float, GAMEPAD_AXIS_COUNT> axes{};
    };

    // 再生中の入力。SystemContext::play_input でシステムに渡す。
    // PlayInputSystem が、フレームの初め（Initialization）に collector から写す。再生中で、Game View
    // にフォーカスがあるときだけ値が入り、ほかのときは空（キー、ボタン、移動量、ホイールが 0）。
    // 読むシステムは、登録に .after = {"PlayInputSystem"} を付ける。UI のシステムが先に動くので、UI が使った
    // マウスのボタンとホイールを隠したあとの値が読める。
    struct PlayInput
    {
        // key は Windows の仮想キーコード（'2'、VK_SPACE など）。
        [[nodiscard]] bool IsKeyDown(int32_t key) const noexcept
        {
            return this->down.Test(key);
        }

        // このフレームに押したか（押した瞬間だけ真）。
        [[nodiscard]] bool WasKeyPressed(int32_t key) const noexcept
        {
            return this->pressed.Test(key);
        }

        // 入力を空にする。has_focus、play_state、collector、ui_pointer、ui_keyboard、text_input_request は変えない。
        void Clear() noexcept
        {
            this->down.Clear();
            this->pressed.Clear();
            this->released.Clear();
            this->mouse_position = {};
            this->mouse_delta = {};
            this->wheel_steps = 0.0f;
            this->right_button = false;
            this->text_events.clear();
            this->gamepad_pressed = {};
            this->gamepad_released = {};
            this->axis_state.Reset();
        }

        // Game View の入力をためる所。ランタイムが、フレームごとに Game View の InputQueue の中身を渡す。
        InputCollector collector;

        // キーとマウスのボタン（VK_LBUTTON、VK_RBUTTON、VK_MBUTTON）の状態。
        KeySet down;
        KeySet pressed;
        // このフレームに離したキーとボタン（離した瞬間だけ真）。
        KeySet released;
        // マウスの位置（Game View の画素。左上が原点）。
        Float2 mouse_position;
        // このフレームのマウスの移動量（画素）。
        Int2 mouse_delta;
        // このフレームのホイールの量（ノッチの数）。
        float wheel_steps = 0.0f;
        bool right_button = false;
        // このフレームに届いた KeyDown、KeyRepeat、Text、Composition。届いた順。文字を入力する部品が読む。
        std::vector<InputEvent> text_events;
        // 文字を入力する部品が、窓に頼むこと。ランタイムが、システムを回したあとに窓へ渡す。
        TextInputRequest text_input_request;
        // Game View がキーボードのフォーカスを持っているか（停止中でも入る）。
        bool has_focus = false;
        // 再生の状態。ランタイムが、システムを回す前に書く。
        PlayState play_state = PlayState::Stopped;
        // 入力の設定の軸。ランタイムが、起動したときと、入力の設定のファイルが変わったときに入れる。Clear
        // では変えない。
        InputAxisSettings axis_settings;

        // ゲームパッドの状態。読む所（とテスト）が、システムを回す前に書く。Clear では変えない。
        std::array<GamepadState, GAMEPAD_COUNT> gamepads;
        // このフレームに押した、離したゲームパッドのボタン。PlayInputSystem が、前のフレームとの差から出す。
        std::array<uint16_t, GAMEPAD_COUNT> gamepad_pressed{};
        std::array<uint16_t, GAMEPAD_COUNT> gamepad_released{};
        std::array<uint16_t, GAMEPAD_COUNT> gamepad_previous_buttons{};
        // 軸の値。PlayInputSystem が、読めるフレームごとに進める。
        InputAxisState axis_state;
        // UI のシステムだけが使う入力。UiPointerSystem が書く。押し始めたボタンを一時停止のあとまで覚えるので、Clear
        // では変えない。
        UiPointer ui_pointer;
        // 文字の入力が使っているキーボード。UiInputFieldSystem が書く。入力中の部品と、離すまで隠すキーを
        // 一時停止のあとまで覚えるので、Clear では変えない。
        UiKeyboard ui_keyboard;
        // クリップボードの読み書き。実行の入口がつなぐ。空なら、コピーと貼り付けは何もしない。
        // テストが、利用者のクリップボードを変えないため。文字は UTF-8。
        std::function<std::string()> read_clipboard;
        std::function<void(std::string_view)> write_clipboard;
        // 再生中（コマ送りのフレームを含む）で、Game View にフォーカスがあるか。Input は、真のときだけ読む。
        bool readable = false;
    };
}

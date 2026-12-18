#pragma once

#include <cstdint>

#include "Core/InputCollector.h"
#include "Core/Math.h"
#include "Scene/InputAxisSettings.h"
#include "Scene/PlayState.h"

namespace SDEngine::Scene
{
    // 再生中の入力。SystemContext::play_input でシステムに渡す。
    // PlayInputSystem が、フレームの初め（Initialization）に collector から写す。再生中で、Game View
    // にフォーカスがあるときだけ値が入り、ほかのときは空（キー、ボタン、移動量、ホイールが 0）。
    // 読むシステムは、登録に .after = {"PlayInputSystem"} を付ける。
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

        // 入力を空にする。has_focus、play_state、collector は変えない。
        void Clear() noexcept
        {
            this->down.Clear();
            this->pressed.Clear();
            this->mouse_delta = {};
            this->wheel_steps = 0.0f;
            this->right_button = false;
        }

        // Game View の入力をためる所。ランタイムが、フレームごとに Game View の InputQueue の中身を渡す。
        InputCollector collector;

        KeySet down;
        KeySet pressed;
        // このフレームのマウスの移動量（画素）。
        Int2 mouse_delta;
        // このフレームのホイールの量（ノッチの数）。
        float wheel_steps = 0.0f;
        bool right_button = false;
        // Game View がキーボードのフォーカスを持っているか（停止中でも入る）。
        bool has_focus = false;
        // 再生の状態。ランタイムが、システムを回す前に書く。
        PlayState play_state = PlayState::Stopped;
        // 入力の設定の軸。ランタイムが、起動したときと、入力の設定のファイルが変わったときに入れる。Clear
        // では変えない。
        InputAxisSettings axis_settings;
    };
}

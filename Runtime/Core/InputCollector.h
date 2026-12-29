#pragma once

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "Core/Input.h"
#include "Core/Math.h"

namespace SDEngine
{
    // 仮想キーコード（0〜255）ごとの 1 ビット。範囲の外のキーは、いつも偽で、書いても何も起きない。
    class KeySet
    {
      public:
        [[nodiscard]] bool Test(int32_t key) const noexcept
        {
            return IsValid(key) && this->bits.test(static_cast<size_t>(key));
        }

        void Set(int32_t key, bool value) noexcept
        {
            if (IsValid(key))
            {
                this->bits.set(static_cast<size_t>(key), value);
            }
        }

        void Clear() noexcept
        {
            this->bits.reset();
        }

      private:
        static constexpr int32_t KEY_COUNT = 256;

        [[nodiscard]] static bool IsValid(int32_t key) noexcept
        {
            return key >= 0 && key < KEY_COUNT;
        }

        std::bitset<KEY_COUNT> bits;
    };

    // 1 フレームぶんの入力をまとめた値。
    struct InputFrame
    {
        // 押したままのキー。
        KeySet down;
        // このフレームに押したキー（押した瞬間だけ真）。
        KeySet pressed;
        // このフレームに離したキー（離した瞬間だけ真）。
        KeySet released;
        // このフレームのマウスの移動量（画素）。
        Int2 mouse_delta;
        // 最後に届いたマウスの位置（描画先の画素）。
        Float2 mouse_position;
        // このフレームのホイールの量（ノッチの数）。
        float wheel_steps = 0.0f;
        // 右ボタンを押したままか。
        bool right_button = false;
        // ウィンドウがキーボードのフォーカスを持っているか。
        bool has_focus = false;
    };

    // マウスのボタンを、キーと同じ KeySet で持つときの値（Windows の VK_LBUTTON、VK_RBUTTON、VK_MBUTTON と同じ）。
    [[nodiscard]] constexpr int32_t MouseButtonKey(MouseButton button) noexcept
    {
        switch (button)
        {
        case MouseButton::Left:
            return 0x01;
        case MouseButton::Right:
            return 0x02;
        case MouseButton::Middle:
            return 0x04;
        }
        return 0;
    }

    // InputQueue から取り出した入力を、フレームごとの値にまとめる。
    // キーと文字の並びのほかは、固定の大きさの状態だけを持つ。文字とキーの無いフレームでは確保しない。
    // メインスレッドで使う。
    class InputCollector
    {
      public:
        // 届いた順に入力を足す。MouseMove はクライアント座標（絶対の位置）で届くので、前の位置との差を足す。
        // 最初の位置と、FocusLost と Reset のあとの最初の位置は、基準になるだけで、移動量に入れない。
        // FocusLost と Reset は、押したままのキーと右ボタンを離したことにする（WM_KEYUP が届かないため）。
        void Collect(std::span<const InputEvent> events) noexcept;

        // マウスのボタンは、MouseButtonKey の値のキーとしても down、pressed、released に入れる。
        // たまった値を返し、フレームごとの値（pressed、released、mouse_delta、wheel_steps）を 0 に戻す。
        // 押したままのキー、右ボタン、フォーカスは残す。フレームに 1 回呼ぶ。
        [[nodiscard]] InputFrame TakeFrame() noexcept;

        // KeyDown、KeyRepeat、Text、Composition を、届いた順に返す。out の中身を捨て、たまった並びと入れ替える。
        // 並びを使い回すので、文字の無いフレームでは確保しない。フレームに 1 回呼ぶ。
        // KeyDown と KeyRepeat の修飾キーは、押したままのキーも見て決めた値。
        void TakeTextEvents(std::vector<InputEvent>& out) noexcept;

      private:
        void Press(int32_t key) noexcept;
        void Release(int32_t key) noexcept;
        void ReleaseAll() noexcept;
        // 修飾キーを、押したままのキーからも補って積む。偽の入力は、修飾キーの欄を持たないため。
        void PushKeyEvent(const InputEvent& event) noexcept;

        InputFrame frame;
        std::vector<InputEvent> text_events;
        Float2 last_position;
        bool has_position = false;
    };
}

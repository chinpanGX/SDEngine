#pragma once

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>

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

    // 1 フレームぶんの入力をまとめた値（FR-PLAY-01）。
    struct InputFrame
    {
        // 押したままのキー。
        KeySet down;
        // このフレームに押したキー（押した瞬間だけ真）。
        KeySet pressed;
        // このフレームのマウスの移動量（画素）。
        Int2 mouse_delta;
        // このフレームのホイールの量（ノッチの数）。
        float wheel_steps = 0.0f;
        // 右ボタンを押したままか。
        bool right_button = false;
        // ウィンドウがキーボードのフォーカスを持っているか。
        bool has_focus = false;
    };

    // InputQueue から取り出した入力を、フレームごとの値にまとめる（FR-PLAY-01）。
    // 固定の大きさの状態だけを持ち、確保しない（D-ENG-37）。メインスレッドで使う。
    class InputCollector
    {
      public:
        // 届いた順に入力を足す。MouseMove はクライアント座標（絶対の位置）で届くので、前の位置との差を足す。
        // 最初の位置と、FocusLost と Reset のあとの最初の位置は、基準になるだけで、移動量に入れない。
        // FocusLost と Reset は、押したままのキーと右ボタンを離したことにする（WM_KEYUP が届かないため）。
        void Collect(std::span<const InputEvent> events) noexcept;

        // たまった値を返し、フレームごとの値（pressed、mouse_delta、wheel_steps）を 0 に戻す。
        // 押したままのキー、右ボタン、フォーカスは残す。フレームに 1 回呼ぶ。
        [[nodiscard]] InputFrame TakeFrame() noexcept;

      private:
        void ReleaseAll() noexcept;

        InputFrame frame;
        Float2 last_position;
        bool has_position = false;
    };
}

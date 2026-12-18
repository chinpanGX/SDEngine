#pragma once

#include <cstdint>
#include <string_view>

#include "Core/Math.h"
#include "Scene/KeyCode.h"

namespace SDEngine::Scene
{
    struct PlayInput;

    // スクリプトから使う入力の機能（Unity の Input に当たる）。PlayInput を読むだけの軽い値で、システムの
    // Update ごとに SystemContext::play_input から作る。読めるのは、再生中で Game View にフォーカスがあるとき
    // だけ。ほかのときと、play_input が無いときは、どの関数も 0 か偽を返す。
    class Input
    {
      public:
        explicit Input(const PlayInput* play_input) noexcept : play_input(play_input)
        {
        }

        // 軸の名前で読む。同じ名前の軸が複数あるときは、絶対値の最も大きい値。名前の軸が無ければ 0。
        [[nodiscard]] float GetAxis(std::string_view axis_name) const noexcept;
        // 平滑化しない値（キーとボタンの軸は -1、0、1）。
        [[nodiscard]] float GetAxisRaw(std::string_view axis_name) const noexcept;

        // 軸の正のボタン（positiveButton か altPositiveButton）で読む。
        [[nodiscard]] bool GetButton(std::string_view axis_name) const noexcept;
        [[nodiscard]] bool GetButtonDown(std::string_view axis_name) const noexcept;
        [[nodiscard]] bool GetButtonUp(std::string_view axis_name) const noexcept;

        [[nodiscard]] bool GetKey(KeyCode key) const noexcept;
        [[nodiscard]] bool GetKeyDown(KeyCode key) const noexcept;
        [[nodiscard]] bool GetKeyUp(KeyCode key) const noexcept;

        // button は 0 が左、1 が右、2 が中。
        [[nodiscard]] bool GetMouseButton(int32_t button) const noexcept;
        [[nodiscard]] bool GetMouseButtonDown(int32_t button) const noexcept;
        [[nodiscard]] bool GetMouseButtonUp(int32_t button) const noexcept;

        // Game View の画素（左上が原点）。
        [[nodiscard]] Float2 GetMousePosition() const noexcept;
        // このフレームのマウスの移動量（画素。下が正）。
        [[nodiscard]] Int2 GetMouseDelta() const noexcept;
        // このフレームのホイールの量（1 目盛りが 1。奥へ回すと正）。
        [[nodiscard]] float GetMouseScrollDelta() const noexcept;

      private:
        [[nodiscard]] bool IsReadable() const noexcept;

        const PlayInput* play_input;
    };
}

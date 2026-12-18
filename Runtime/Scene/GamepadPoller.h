#pragma once

#include <array>
#include <cstdint>

#include <windows.h>
#include <Xinput.h>

#include "Scene/PlayInput.h"

namespace SDEngine::Scene
{
    // XInput の 1 台の値を、GamepadState（スティックは -1〜1、トリガーは 0〜1）にする。
    [[nodiscard]] GamepadState ToGamepadState(const XINPUT_GAMEPAD& pad) noexcept;

    // XInput の 0〜3 番のゲームパッドを読む。未接続の番号は空の状態にする。
    class GamepadPoller
    {
      public:
        // 毎フレーム、PlayInputSystem を回す前に呼ぶ。ヒープを確保しない。
        void Poll(std::array<GamepadState, GAMEPAD_COUNT>& gamepads) noexcept;

      private:
        // 未接続の番号を読み直すまでに飛ばす回数。
        std::array<uint32_t, GAMEPAD_COUNT> skip_counts{};
    };
}

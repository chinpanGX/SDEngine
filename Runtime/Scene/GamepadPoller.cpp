#include "pch.h"
#include "Scene/GamepadPoller.h"

#include <algorithm>

#pragma comment(lib, "xinput.lib")

namespace SDEngine::Scene
{
    namespace
    {
        // 未接続の番号の XInputGetState は遅い（数百マイクロ秒かかることがある）ので、毎フレームは読まない。
        constexpr uint32_t DISCONNECTED_SKIP_POLLS = 60;

        // -32768 は 32767 で割ると -1 を少し超えるので、-1 に揃える。
        [[nodiscard]] float ToStick(SHORT value) noexcept
        {
            return std::clamp(static_cast<float>(value) / 32767.0f, -1.0f, 1.0f);
        }

        [[nodiscard]] float ToTrigger(BYTE value) noexcept
        {
            return static_cast<float>(value) / 255.0f;
        }
    }

    GamepadState ToGamepadState(const XINPUT_GAMEPAD& pad) noexcept
    {
        return {.buttons = pad.wButtons,
                .axes = {ToTrigger(pad.bLeftTrigger), ToTrigger(pad.bRightTrigger), ToStick(pad.sThumbLX),
                         ToStick(pad.sThumbLY), ToStick(pad.sThumbRX), ToStick(pad.sThumbRY)}};
    }

    void GamepadPoller::Poll(std::array<GamepadState, GAMEPAD_COUNT>& gamepads) noexcept
    {
        for (size_t pad = 0; pad < GAMEPAD_COUNT; ++pad)
        {
            if (this->skip_counts[pad] > 0)
            {
                --this->skip_counts[pad];
                gamepads[pad] = {};
                continue;
            }
            XINPUT_STATE state{};
            if (XInputGetState(static_cast<DWORD>(pad), &state) != ERROR_SUCCESS)
            {
                this->skip_counts[pad] = DISCONNECTED_SKIP_POLLS;
                gamepads[pad] = {};
                continue;
            }
            gamepads[pad] = ToGamepadState(state.Gamepad);
        }
    }
}

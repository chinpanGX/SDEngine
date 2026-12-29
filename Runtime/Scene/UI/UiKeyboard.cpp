#include "pch.h"
#include "Scene/UI/UiKeyboard.h"

#include "Scene/PlayInput.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr int32_t KEY_COUNT = 256;

        [[nodiscard]] constexpr bool IsMouseButton(int32_t key) noexcept
        {
            return key == MouseButtonKey(MouseButton::Left) || key == MouseButtonKey(MouseButton::Right) ||
                   key == MouseButtonKey(MouseButton::Middle);
        }
    }

    void HideKeyboard(PlayInput& input, bool is_active, float delta_seconds)
    {
        KeySet& captured = input.ui_keyboard.captured;
        bool hid_key = false;
        for (int32_t key = 0; key < KEY_COUNT; ++key)
        {
            // マウスのボタンは、UiPointerSystem が隠す。
            if (IsMouseButton(key))
            {
                continue;
            }
            const bool was_down = input.down.Test(key);
            const bool was_pressed = input.pressed.Test(key);
            const bool was_released = input.released.Test(key);
            if (is_active && was_pressed)
            {
                captured.Set(key, true);
            }
            // 離したフレームも隠す（押したことを見せていないので、離したことも見せない）。
            if ((is_active || captured.Test(key)) && (was_down || was_pressed || was_released))
            {
                input.down.Set(key, false);
                input.pressed.Set(key, false);
                input.released.Set(key, false);
                hid_key = true;
            }
            if (!was_down)
            {
                captured.Set(key, false);
            }
        }
        if (hid_key)
        {
            // PlayInputSystem が先に軸を進めているので、隠したキーの分を除いて進め直す。
            input.axis_state.Reapply(input, delta_seconds);
        }
    }
}

#include "pch.h"
#include "Scene/UI/UiPointerSystem.h"

#include <array>

#include "Scene/KeyCode.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/UiHitTest.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr int32_t LEFT_BUTTON = static_cast<int32_t>(KeyCode::Mouse0);
        constexpr int32_t RIGHT_BUTTON = static_cast<int32_t>(KeyCode::Mouse1);
        constexpr int32_t MIDDLE_BUTTON = static_cast<int32_t>(KeyCode::Mouse2);
        constexpr std::array<int32_t, 3> MOUSE_BUTTONS = {LEFT_BUTTON, RIGHT_BUTTON, MIDDLE_BUTTON};
    }

    SDENGINE_SYSTEM(UiPointerSystem, FrameTiming::Initialization, .after = {"PlayInputSystem"},
                    .run_mode = SystemRunMode::Always, .runs_first = true)

    void UiPointerSystem::Update(SystemContext& context)
    {
        if (context.play_input == nullptr)
        {
            return;
        }
        PlayInput& input = *context.play_input;
        UiPointer& pointer = input.ui_pointer;
        if (!input.readable)
        {
            // フォーカスを失うと押したままのボタンは続かないので、戻るときのクリックを隠さないように消す。
            // フォーカスを持ったままの一時停止だけは残す（再開したときに押したままなら、また隠すため）。
            const bool keeps_capture = input.has_focus && input.play_state == PlayState::Paused;
            const KeySet captured = keeps_capture ? pointer.captured : KeySet{};
            const Guid pressed_selectable = keeps_capture ? pointer.pressed_selectable : Guid{};
            pointer = {};
            pointer.captured = captured;
            pointer.pressed_selectable = pressed_selectable;
            return;
        }

        pointer.is_active = true;
        pointer.screen_position =
            InputToScreen(input.mouse_position, context.scene.GetUiInputRect(), context.scene.GetUiScreenSize());
        pointer.hit = FindTopRaycastTarget(context.scene, pointer.screen_position);
        pointer.left_down = input.down.Test(LEFT_BUTTON);
        pointer.left_pressed = input.pressed.Test(LEFT_BUTTON);
        pointer.left_released = input.released.Test(LEFT_BUTTON);

        pointer.wheel_steps = 0.0f;

        const bool has_hit = pointer.hit != Guid{};
        bool hid_button = false;
        for (const int32_t button : MOUSE_BUTTONS)
        {
            // UI の外で押し始めたボタンは、UI の上へ動かしても隠さない。
            if (!pointer.captured.Test(button) && !(input.pressed.Test(button) && has_hit))
            {
                continue;
            }
            // 離したフレームも隠す（押したことを見せていないので、離したことも見せない）。
            pointer.captured.Set(button, input.down.Test(button));
            input.down.Set(button, false);
            input.pressed.Set(button, false);
            input.released.Set(button, false);
            if (button == RIGHT_BUTTON)
            {
                input.right_button = false;
            }
            hid_button = true;
        }

        // UI の外で押し始めたボタンを押しているあいだのホイールは、スクリプトの操作の続きなので隠さない。
        const bool outside_drag =
            input.down.Test(LEFT_BUTTON) || input.down.Test(RIGHT_BUTTON) || input.down.Test(MIDDLE_BUTTON);
        if (!outside_drag && (hid_button || has_hit))
        {
            pointer.wheel_steps = input.wheel_steps;
            input.wheel_steps = 0.0f;
        }
        if (hid_button)
        {
            // PlayInputSystem が先に軸を進めているので、隠したボタンの分を除いて進め直す。
            input.axis_state.Reapply(input, context.time.delta_seconds);
        }
    }
}

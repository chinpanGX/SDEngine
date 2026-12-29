#include "pch.h"
#include "Scene/PlayInputSystem.h"

#include "Scene/PlayInput.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(PlayInputSystem, FrameTiming::Initialization, .run_mode = SystemRunMode::Always, .runs_first = true)

    void PlayInputSystem::Update(SystemContext& context)
    {
        if (context.play_input == nullptr)
        {
            return;
        }
        PlayInput& input = *context.play_input;
        // 停止中と一時停止中も取り出す（たまった入力が、再生を始めたフレームに流れ込まないように）。
        const InputFrame frame = input.collector.TakeFrame();
        input.has_focus = frame.has_focus;
        // 読めないフレームの文字も取り出して捨てる（再生を始めたフレームに流れ込まないように）。
        input.collector.TakeTextEvents(input.text_events);
        // 読めないフレームも前の状態を写す（読めるようになったフレームに、押したままのボタンを押したと数えないため）。
        for (size_t pad = 0; pad < GAMEPAD_COUNT; ++pad)
        {
            const uint16_t current = input.gamepads[pad].buttons;
            const uint16_t previous = input.gamepad_previous_buttons[pad];
            input.gamepad_pressed[pad] = static_cast<uint16_t>(current & ~previous);
            input.gamepad_released[pad] = static_cast<uint16_t>(previous & ~current);
            input.gamepad_previous_buttons[pad] = current;
        }
        // is_playing は、再生中とコマ送りのフレームで真。
        input.readable = context.is_playing && frame.has_focus;
        if (!input.readable)
        {
            input.Clear();
            return;
        }
        input.down = frame.down;
        input.pressed = frame.pressed;
        input.released = frame.released;
        input.mouse_position = frame.mouse_position;
        input.mouse_delta = frame.mouse_delta;
        input.wheel_steps = frame.wheel_steps;
        input.right_button = frame.right_button;
        // 番号を増やす前の日本語入力の文字は、別の欄に向けたもの。キーボードの文字（番号 0）は残す。
        std::erase_if(input.text_events, [&input](const InputEvent& event) {
            return event.generation != 0 && event.generation != input.text_input_request.generation;
        });
        input.axis_state.Update(input, context.time.delta_seconds);
    }
}

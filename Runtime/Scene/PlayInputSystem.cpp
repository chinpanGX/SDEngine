#include "pch.h"
#include "Scene/PlayInputSystem.h"

#include "Scene/PlayInput.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(PlayInputSystem, FrameTiming::Initialization, .run_mode = SystemRunMode::Always)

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
        // is_playing は、再生中とコマ送りのフレームで真。
        if (!context.is_playing || !frame.has_focus)
        {
            input.Clear();
            return;
        }
        input.down = frame.down;
        input.pressed = frame.pressed;
        input.mouse_delta = frame.mouse_delta;
        input.wheel_steps = frame.wheel_steps;
        input.right_button = frame.right_button;
    }
}

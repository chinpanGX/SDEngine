#pragma once

#include "Core/Guid.h"
#include "Core/InputCollector.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // UI のシステムだけが使うマウスの入力。UiPointerSystem が、スクリプトから隠す前の値を書く。
    struct UiPointer
    {
        // 再生中で、入力を読めるフレームだけ真。偽のとき、下の hit と left_* は空。
        bool is_active = false;
        // 画面の px（左上が原点）。絵の外では、画面の範囲を超える値になる。
        Vector2 screen_position;
        // マウスの位置にある、一番手前の Raycast Target。
        Guid hit;
        // 隠す前の左ボタン。
        bool left_down = false;
        bool left_pressed = false;
        bool left_released = false;
        // UI が使うホイールの量（ノッチの数）。スクリプトから隠したフレームだけ、隠す前の値。ほかは 0。
        float wheel_steps = 0.0f;
        // UI が取ったマウスのボタン。離すまで残る。
        KeySet captured;
        // 押している部品（Button など）。離すまで残る。
        Guid pressed_selectable;
        // このフレームに押していた部品。離したフレームにも残る。
        Guid active_selectable;
        // このフレームに、部品を押し始めたか。
        bool has_press_started = false;
    };
}

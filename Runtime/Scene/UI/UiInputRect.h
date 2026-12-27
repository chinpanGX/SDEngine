#pragma once

namespace SDEngine::Scene
{
    // 入力の座標（PlayInput::mouse_position）の中で、絵を出している範囲（px。左上が原点）。
    // 幅か高さが 0 なら、入力の座標と画面の px が同じとして扱う。
    struct UiInputRect
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        [[nodiscard]] bool operator==(const UiInputRect&) const = default;
    };
}

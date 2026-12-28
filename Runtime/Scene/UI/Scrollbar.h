#pragma once

#include <cstdint>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/Selectable.h"
#include "Scene/UI/Slider.h"

namespace SDEngine::Scene
{
    // Scroll Rect の位置を示し、ドラッグで動かす棒。Scroll Rect から指されていなくても、value は動く。
    // 再生中は、つながった Scroll Rect に合わせて value と size が書き換わる。
    struct Scrollbar : SelectableSettings
    {
        // Rect Transform を持つ子孫。アンカーは value と size から決まり、自分のアンカーは使われない。
        EntityRef handle_rect;
        SliderDirection direction = SliderDirection::LeftToRight;
        // 0〜1。
        float value = 0.0f;
        // つまみの長さの割合。0〜1。
        float size = 0.2f;
    };

    // 棒の状態（ランタイム専用。保存しない、エディタに送らない）。UiScrollbarSystem が付けて、消す。
    struct ScrollbarState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // 画面に出している値と長さ。0〜1。停止中は、保存する value と size に書かずに、ここだけに出す。
        float shown_value = 0.0f;
        float shown_size = 1.0f;
        // 最後に Scroll Rect と合わせた value。これと違えば、操作かスクリプトが書いた値とみなす。
        float applied_value = 0.0f;
        // applied_value を合わせた相手。空なら、まだ合わせていない。
        Guid applied_scroll_rect;
        // 0 が横、1 が縦。
        int32_t applied_axis = 0;
        // 最後の配置で、Scroll Rect とつながった。
        bool is_connected = false;
        // 最後の配置で使えたつまみ。使えなければ空。
        Guid handle_entity;
        // 押した点と、ドラッグで最後に値を求めた点。描画の解像度の px。
        Vector2 press_cursor;
        Vector2 last_cursor;
        // 押したあとに動いた。
        bool is_dragging = false;
        // つまみの中心から、押した点まで。つまみの局所座標。
        float grab_offset = 0.0f;
    };
}

#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // Rect Transform のアンカーの代わりに使う値（ランタイム専用。保存しない、エディタに送らない）。
    // Rect Transform を書き換えると、保存する値と Undo が変わるので、分けて持つ。
    struct UiDrivenAnchors
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        Vector2 anchor_min;
        Vector2 anchor_max;
        // UiSliderVisualSystem だけが使う。このフレームに書いた印。
        bool visited = false;
    };
}

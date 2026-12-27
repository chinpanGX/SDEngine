#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 部品が Image と Text に掛ける色と、隠す印（ランタイム専用。保存しない、エディタに送らない）。
    // Image と Text の color を書き換えると保存する値が変わるので、別に持つ。
    // 書く側は、毎フレーム値と印（has_color、has_hidden）を書く。印の無い値は、UiSelectableColorSystem が元に戻す。
    struct UiGraphicTint
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // リニア。Image と Text の color に掛ける。
        Color color{1.0f, 1.0f, 1.0f, 1.0f};
        // 真なら描かない。
        bool is_hidden = false;
        // このフレームに color を書いた印。
        bool has_color = false;
        // このフレームに is_hidden を書いた印。
        bool has_hidden = false;
    };
}

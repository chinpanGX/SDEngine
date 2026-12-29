#pragma once

#include "Core/Guid.h"
#include "Core/InputCollector.h"

namespace SDEngine::Scene
{
    struct PlayInput;

    // 文字の入力がキーボードを使っているあいだの印。UiInputFieldSystem が書く。
    struct UiKeyboard
    {
        // 入力中の Input Field。無ければ空。
        Guid focused;
        // 入力中に押したキー。離すまで隠す。
        KeySet captured;
    };

    // マウスのボタンを除くキーを、スクリプトから隠す。隠したら、キーに割り当てた軸も進め直す。
    // is_active は、このフレームのキーを Input Field が使ったか。偽でも、captured のキーは離すまで隠す。
    void HideKeyboard(PlayInput& input, bool is_active, float delta_seconds);
}

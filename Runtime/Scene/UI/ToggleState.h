#pragma once

namespace SDEngine::Scene
{
    // Toggle の前のフレームの値（ランタイム専用。保存しない、エディタに送らない）。UiToggleSystem が付けて、消す。
    struct ToggleState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // 前のフレームの終わりの is_on。一時停止中は変えない。
        bool was_on = false;
    };
}

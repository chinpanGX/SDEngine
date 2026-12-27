#pragma once

#include <optional>

namespace SDEngine::Scene
{
    // Slider のドラッグの途中の値（ランタイム専用。保存しない、エディタに送らない）。UiSliderSystem が付けて、消す。
    struct SliderState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // つまみを押したときの、マウスの割合と値の割合の差。
        float grab_offset = 0.0f;
        // この押しで最後に見た、マウスの割合。まだ見ていなければ空。
        std::optional<float> previous_ratio;
    };
}

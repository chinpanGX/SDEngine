#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // Scroll Rect の式。軸ごとに使う。Unity と同じ値になる。

    // 端の超え。範囲を動かして枠に合わせるための移動量で、合っていれば 0。axis は 0 が X、1 が Y。
    [[nodiscard]] float CalculateScrollOverflow(float content_min, float content_size, float view_min, float view_size,
                                                int32_t axis) noexcept;
    // 端を超えてドラッグしたときに、実際に見せる超え。引くほど重くなり、枠の大きさには届かない。
    [[nodiscard]] float RubberDelta(float overflow, float view_size) noexcept;
    // current を target へなめらかに近づけた値。velocity は、次の呼び出しに渡す。target は超えない。
    [[nodiscard]] float SmoothDamp(float current, float target, float& velocity, float smooth_time,
                                   float delta) noexcept;
}

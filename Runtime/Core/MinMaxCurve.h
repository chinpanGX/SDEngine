#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine
{
    // time は 0〜1 の進み。ratio は粒ごとに決めた 0〜1 の割合。ヒープを確保しない。
    [[nodiscard]] float EvaluateMinMaxCurve(const MinMaxCurve& value, float time, float ratio);
    // value.min_max_state の代わりに、mode の決め方で引く。
    // 値を写して決め方を書き換えると、曲線の点の配列を確保するので、別に受け取る。
    [[nodiscard]] float EvaluateMinMaxCurve(const MinMaxCurve& value, MinMaxCurveMode mode, float time, float ratio);
    // RandomColor は time を使わず、ratio を max_gradient の時間にする。
    // ratio は粒が消えるまで変わらないので、RandomColor の色は寿命の中で変わらない。
    [[nodiscard]] Color EvaluateMinMaxGradient(const MinMaxGradient& value, float time, float ratio);
}

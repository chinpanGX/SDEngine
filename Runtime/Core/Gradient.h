#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine
{
    // 0〜1 の時間と、ファイルの 0〜65535 の整数。0〜1 の外の時間は、端に収める。
    [[nodiscard]] uint32_t GradientTimeToTicks(float time) noexcept;
    [[nodiscard]] float GradientTimeFromTicks(uint32_t ticks) noexcept;

    // リニアの 2 つの色を、sRGB の値にしてから混ぜ、リニアへ戻す。不透明度は、そのまま混ぜる。
    // ratio 0 が from、1 が to。
    [[nodiscard]] Color MixColorInSrgb(const Color& from, const Color& to, float ratio) noexcept;

    // time は 0〜1 の進み。点が無ければ白、不透明。色と不透明度は、別々に求める。ヒープを確保しない。
    // 進みは、最初の点と最後の点の時間の間に収める。時間が進み以上の最初の点を選ぶ。
    // 点の時間が進みと同じなら、その点の値。違えば、Blend は前の点と混ぜ、Fixed はその点の値。
    // そのため、同じ時間の点が並ぶと、その時間では組の最初の点の値になる（Unity と同じ）。
    [[nodiscard]] Color EvaluateGradient(const Gradient& gradient, float time);
}

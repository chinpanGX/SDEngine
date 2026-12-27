#pragma once

#include <optional>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/UiLayoutResult.h"

// Slider の値と割合の換算。Scene を見ない。
namespace SDEngine::Scene
{
    [[nodiscard]] constexpr bool IsVertical(SliderDirection direction) noexcept
    {
        return direction == SliderDirection::BottomToTop || direction == SliderDirection::TopToBottom;
    }

    [[nodiscard]] constexpr bool IsReversed(SliderDirection direction) noexcept
    {
        return direction == SliderDirection::RightToLeft || direction == SliderDirection::TopToBottom;
    }

    // 範囲に切り、whole_numbers なら四捨五入する。value か max - min が有限でなければ、value をそのまま返す。
    [[nodiscard]] float SanitizeSliderValue(const Slider& slider, float value) noexcept;

    // 値の割合（0〜1）。範囲の幅が 0 か、値か幅が有限でなければ 0。
    [[nodiscard]] float GetSliderRatio(const Slider& slider) noexcept;

    // 四角の中の点の割合。向きも見る。0〜1 には切らない。軸の長さが 0 以下か、割合が有限でなければ空。
    [[nodiscard]] std::optional<float> GetPointerRatio(const UiRect& rect, Vector2 local,
                                                       SliderDirection direction) noexcept;
}

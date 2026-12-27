#include "pch.h"
#include "Scene/UI/SliderMath.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    float SanitizeSliderValue(const Slider& slider, float value) noexcept
    {
        if (!std::isfinite(value) || !std::isfinite(slider.max_value - slider.min_value))
        {
            return value;
        }
        // Min が Max より大きいこともある。std::clamp は、逆の範囲を渡せない。
        const auto [low, high] = std::minmax(slider.min_value, slider.max_value);
        const float clamped = std::clamp(value, low, high);
        return slider.whole_numbers ? std::round(clamped) : clamped;
    }

    float GetSliderRatio(const Slider& slider) noexcept
    {
        const float width = slider.max_value - slider.min_value;
        if (width == 0.0f || !std::isfinite(width) || !std::isfinite(slider.value))
        {
            return 0.0f;
        }
        return std::clamp((slider.value - slider.min_value) / width, 0.0f, 1.0f);
    }

    std::optional<float> GetPointerRatio(const UiRect& rect, Vector2 local, SliderDirection direction) noexcept
    {
        const bool is_vertical = IsVertical(direction);
        const float size = is_vertical ? rect.size.y : rect.size.x;
        const float offset = is_vertical ? local.y - rect.min.y : local.x - rect.min.x;
        const float ratio = offset / size;
        if (size <= 0.0f || !std::isfinite(ratio))
        {
            return std::nullopt;
        }
        return IsReversed(direction) ? 1.0f - ratio : ratio;
    }
}

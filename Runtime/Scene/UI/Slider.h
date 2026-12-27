#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/Selectable.h"

namespace SDEngine::Scene
{
    // Value が増える向き。保存の値は、Unity の Slider.Direction に合わせる。
    enum class SliderDirection : uint32_t
    {
        LeftToRight = 0,
        RightToLeft = 1,
        BottomToTop = 2,
        TopToBottom = 3,
    };

    // ドラッグとクリックで value が変わる部品。操作で変わったフレームだけ、WasChangedByUser が真になる。
    struct Slider : SelectableSettings
    {
        // Rect Transform を持つエンティティ。アンカーは value から決まり、自分のアンカーは使われない。
        EntityRef fill_rect;
        EntityRef handle_rect;
        SliderDirection direction = SliderDirection::LeftToRight;
        float min_value = 0.0f;
        float max_value = 1.0f;
        bool whole_numbers = false;
        // スクリプトが書いた値は、同じフレームの Presentation で範囲と整数に直る。
        float value = 0.0f;
    };
}

#include "pch.h"
#include "Scene/UI/Slider.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(SliderDirection, LeftToRight, RightToLeft, BottomToTop, TopToBottom)

    // Unity の Slider はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(Slider, "UI", ClassId::Script, SDENGINE_SELECTABLE_FIELDS,
                       SDENGINE_FIELD(fill_rect, .required_components = {"RectTransform"}),
                       SDENGINE_FIELD(handle_rect, .required_components = {"RectTransform"}), SDENGINE_FIELD(direction),
                       SDENGINE_FIELD(min_value), SDENGINE_FIELD(max_value), SDENGINE_FIELD(whole_numbers),
                       SDENGINE_FIELD(value))
}

#include "pch.h"
#include "Scene/UI/Slider.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/UI/Scrollbar.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(SliderDirection, LeftToRight, RightToLeft, BottomToTop, TopToBottom)

    // Unity の Slider はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(Slider, "UI", ClassId::Script, SDENGINE_SELECTABLE_FIELDS,
                       SDENGINE_FIELD(fill_rect, .required_components = {"RectTransform"}),
                       SDENGINE_FIELD(handle_rect, .required_components = {"RectTransform"}), SDENGINE_FIELD(direction),
                       SDENGINE_FIELD(min_value), SDENGINE_FIELD(max_value), SDENGINE_FIELD(whole_numbers),
                       SDENGINE_FIELD(value))

    // 列挙の型情報は 1 つの .cpp にしか置けないので、SliderDirection を使う Scrollbar もここで登録する。
    SDENGINE_COMPONENT(Scrollbar, "UI", ClassId::Script, SDENGINE_SELECTABLE_FIELDS,
                       SDENGINE_FIELD(handle_rect, .required_components = {"RectTransform"}), SDENGINE_FIELD(direction),
                       SDENGINE_FIELD(value, .range = FieldRange{0.0f, 1.0f}),
                       SDENGINE_FIELD(size, .range = FieldRange{0.0f, 1.0f}))
}

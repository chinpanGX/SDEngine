#include "pch.h"
#include "Scene/UI/ScrollRect.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(ScrollMovementType, Unrestricted, Elastic, Clamped)

    // Unity の Scroll Rect はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(ScrollRect, "UI", ClassId::Script, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(content, .required_components = {"RectTransform"}),
                       SDENGINE_FIELD(viewport, .required_components = {"RectTransform"}), SDENGINE_FIELD(horizontal),
                       SDENGINE_FIELD(vertical), SDENGINE_FIELD(movement_type),
                       SDENGINE_FIELD(elasticity, .min = 0.0f,
                                      .visible_if = FieldCondition::Equals("movementType", "Elastic")),
                       SDENGINE_FIELD(inertia),
                       SDENGINE_FIELD(deceleration_rate, .range = FieldRange{0.0f, 1.0f},
                                      .visible_if = FieldCondition::Equals("inertia", true)),
                       SDENGINE_FIELD(scroll_sensitivity),
                       SDENGINE_FIELD(horizontal_scrollbar, .required_components = {"Scrollbar"}),
                       SDENGINE_FIELD(vertical_scrollbar, .required_components = {"Scrollbar"}))
}

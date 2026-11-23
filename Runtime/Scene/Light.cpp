#include "pch.h"
#include "Scene/Light.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(LightType, Directional, Point, Spot)
    SDENGINE_ENUM(ShadowType, NoShadows, SoftShadows)

    SDENGINE_COMPONENT(Light, "Rendering", ClassId::Light, SDENGINE_FIELD(enabled), SDENGINE_FIELD(type),
                       SDENGINE_FIELD(range, .min = 0.0f,
                                      .visible_if = FieldCondition::NotEquals("type", "Directional")),
                       SDENGINE_FIELD(spot_angle, .range = FieldRange{1.0f, 179.0f},
                                      .visible_if = FieldCondition::Equals("type", "Spot")),
                       SDENGINE_FIELD(inner_spot_angle, .range = FieldRange{0.0f, 179.0f},
                                      .visible_if = FieldCondition::Equals("type", "Spot")),
                       SDENGINE_FIELD(color), SDENGINE_FIELD(intensity, .min = 0.0f), SDENGINE_FIELD(shadow_type),
                       SDENGINE_FIELD(depth_bias, .range = FieldRange{0.0f, 10.0f},
                                      .visible_if = FieldCondition::Equals("shadow_type", "SoftShadows")),
                       SDENGINE_FIELD(normal_bias, .range = FieldRange{0.0f, 10.0f},
                                      .visible_if = FieldCondition::Equals("shadow_type", "SoftShadows")))
}

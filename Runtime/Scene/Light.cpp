#include "pch.h"
#include "Scene/Light.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(LightType, Directional, Point, Spot)
    SDENGINE_ENUM(ShadowType, NoShadows, SoftShadows)

    SDENGINE_COMPONENT(Light, "Rendering", ClassId::Light, SDENGINE_FIELD(enabled), SDENGINE_FIELD(type),
                       SDENGINE_FIELD(color), SDENGINE_FIELD(intensity, .min = 0.0f), SDENGINE_FIELD(shadow_type))
}

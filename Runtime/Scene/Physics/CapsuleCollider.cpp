#include "pch.h"
#include "Scene/Physics/CapsuleCollider.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(CapsuleDirection, XAxis, YAxis, ZAxis)

    SDENGINE_COMPONENT(CapsuleCollider, "Physics", ClassId::CapsuleCollider, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(is_trigger), SDENGINE_FIELD(material, .asset_type = "PhysicsMaterial"),
                       SDENGINE_FIELD(center), SDENGINE_FIELD(radius, .min = 0.0f),
                       SDENGINE_FIELD(height, .min = 0.0f),
                       SDENGINE_FIELD(direction, .enum_labels = {"X-Axis", "Y-Axis", "Z-Axis"}))
}

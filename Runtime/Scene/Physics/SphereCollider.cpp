#include "pch.h"
#include "Scene/Physics/SphereCollider.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(SphereCollider, "Physics", ClassId::SphereCollider, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(is_trigger), SDENGINE_FIELD(material, .asset_type = "PhysicsMaterial"),
                       SDENGINE_FIELD(center), SDENGINE_FIELD(radius, .min = 0.0f))
}

#include "pch.h"
#include "Scene/Physics/BoxCollider.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(BoxCollider, "Physics", ClassId::BoxCollider, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(is_trigger), SDENGINE_FIELD(material, .asset_type = "PhysicsMaterial"),
                       SDENGINE_FIELD(center), SDENGINE_FIELD(size))
}

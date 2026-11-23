#include "pch.h"
#include "Scene/Transform.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(Transform, "Transform", ClassId::Transform, SDENGINE_FIELD(local_position),
                       SDENGINE_FIELD(local_rotation), SDENGINE_FIELD(local_scale))
}

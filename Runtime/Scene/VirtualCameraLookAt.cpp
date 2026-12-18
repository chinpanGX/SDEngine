#include "pch.h"
#include "Scene/VirtualCameraLookAt.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(VirtualCameraLookAt, "Camera", ClassId::Script, SDENGINE_FIELD(look_at_offset))
}

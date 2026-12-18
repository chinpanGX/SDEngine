#include "pch.h"
#include "Scene/VirtualCameraFollow.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(VirtualCameraFollow, "Camera", ClassId::Script, SDENGINE_FIELD(follow_offset),
                       SDENGINE_FIELD(position_damping))
}

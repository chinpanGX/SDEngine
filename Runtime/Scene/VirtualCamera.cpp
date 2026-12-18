#include "pch.h"
#include "Scene/VirtualCamera.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(VirtualCamera, "Camera", ClassId::Script, SDENGINE_FIELD(priority),
                       SDENGINE_FIELD(tracking_target, .required_components = {"Transform"}),
                       SDENGINE_FIELD(look_at_target, .required_components = {"Transform"}))
}

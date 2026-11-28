#include "pch.h"
#include "Scene/OrbitCamera.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(OrbitCamera, "Camera", ClassId::Script,
                       SDENGINE_FIELD(target, .required_components = {"Transform"}))
}

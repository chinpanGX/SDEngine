#include "pch.h"
#include "Scene/ReflectionProbe.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(ReflectionProbe, "Rendering", ClassId::ReflectionProbe, SDENGINE_FIELD(box_size),
                       SDENGINE_FIELD(box_offset), SDENGINE_FIELD(box_projection))
}

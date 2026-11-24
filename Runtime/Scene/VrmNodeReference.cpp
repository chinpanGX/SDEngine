#include "pch.h"
#include "Scene/VrmNodeReference.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(VrmNodeReference, "Rendering", ClassId::Script, SDENGINE_FIELD(vrm), SDENGINE_FIELD(node_index))
}

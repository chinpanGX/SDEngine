#include "pch.h"
#include "Scene/MeshRenderer.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(MeshRenderer, "Rendering", ClassId::MeshRenderer, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(materials, .asset_type = "Material"))
}

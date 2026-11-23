#include "pch.h"
#include "Scene/SkinnedMeshRenderer.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(SkinnedMeshRenderer, "Rendering", ClassId::SkinnedMeshRenderer, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(mesh, .asset_type = "Mesh"), SDENGINE_FIELD(materials, .asset_type = "Material"),
                       SDENGINE_FIELD(bones), SDENGINE_FIELD(root_bone))
}

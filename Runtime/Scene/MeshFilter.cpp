#include "pch.h"
#include "Scene/MeshFilter.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(MeshFilter, "Rendering", ClassId::MeshFilter, SDENGINE_FIELD(mesh, .asset_type = "Mesh"))
}

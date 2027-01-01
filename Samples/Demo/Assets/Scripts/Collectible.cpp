#include "Collectible.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(Collectible, "Script", ClassId::Script, SDENGINE_FIELD(radius, .min = 0.0f, .unit = "m"))
}

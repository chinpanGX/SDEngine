#include "SceneSwitcher.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(SceneSwitcher, "Script", ClassId::Script, SDENGINE_FIELD(next_scene),
                       SDENGINE_FIELD(wait_seconds, .min = 0.0f, .unit = "sec"))
}

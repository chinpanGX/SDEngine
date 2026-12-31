#include "CharacterWalk.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(CharacterWalk, "Physics", ClassId::Script, SDENGINE_FIELD(speed, .min = 0.0f),
                       SDENGINE_FIELD(turn_seconds, .min = 0.0f))
}

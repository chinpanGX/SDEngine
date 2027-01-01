#include "CheckpointSaver.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_SHARED_STRUCT(CheckpointData, SDENGINE_FIELD(position), SDENGINE_FIELD(collected))

    SDENGINE_COMPONENT(CheckpointSaver, "Script", ClassId::Script, SDENGINE_FIELD(save_name))
}

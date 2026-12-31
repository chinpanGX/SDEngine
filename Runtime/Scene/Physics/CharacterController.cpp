#include "pch.h"
#include "Scene/Physics/CharacterController.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(CharacterController, "Physics", ClassId::CharacterController, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(slope_limit, .min = 0.0f, .max = 180.0f),
                       SDENGINE_FIELD(step_offset, .min = 0.0f), SDENGINE_FIELD(skin_width, .min = 0.0001f),
                       SDENGINE_FIELD(min_move_distance, .min = 0.0f), SDENGINE_FIELD(center),
                       SDENGINE_FIELD(radius, .min = 0.0f), SDENGINE_FIELD(height, .min = 0.0f))
}

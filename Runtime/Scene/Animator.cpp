#include "pch.h"
#include "Scene/Animator.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(Animator, "Animation", ClassId::Script, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(controller, .asset_type = "AnimatorController", .omit_default = true),
                       SDENGINE_FIELD(clips, .asset_type = "AnimationClip"), SDENGINE_FIELD(current_clip, .min = 0.0f),
                       SDENGINE_FIELD(speed, .min = 0.0f), SDENGINE_FIELD(loop))
}

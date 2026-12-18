#include "pch.h"
#include "Scene/CameraBrain.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // 並びと保存の値は、Cinemachine の CinemachineBlendDefinition.Styles（Custom を除く）に合わせる。
    SDENGINE_ENUM(CameraBlendStyle, Cut, EaseInOut, EaseIn, EaseOut, HardIn, HardOut, Linear)

    SDENGINE_COMPONENT(CameraBrain, "Camera", ClassId::Script, SDENGINE_FIELD(default_blend_style),
                       SDENGINE_FIELD(default_blend_time, .range = FieldRange{0.0f, 1000.0f}))
}

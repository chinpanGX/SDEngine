#include "pch.h"
#include "Scene/UI/RectMask2D.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // Unity の Rect Mask 2D はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(RectMask2D, "UI", ClassId::Script, SDENGINE_FIELD(enabled))
}

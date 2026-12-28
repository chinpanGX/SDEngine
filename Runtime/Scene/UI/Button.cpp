#include "pch.h"
#include "Scene/UI/Button.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // Unity の Button はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(Button, "UI", ClassId::Script, SDENGINE_SELECTABLE_FIELDS)
}

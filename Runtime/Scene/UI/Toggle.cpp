#include "pch.h"
#include "Scene/UI/Toggle.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // Unity の Toggle はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(Toggle, "UI", ClassId::Script, SDENGINE_SELECTABLE_FIELDS, SDENGINE_FIELD(is_on),
                       SDENGINE_FIELD(graphic), SDENGINE_FIELD(group, .required_components = {"ToggleGroup"}))
}

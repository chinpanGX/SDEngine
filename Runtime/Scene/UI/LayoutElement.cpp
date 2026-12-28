#include "pch.h"
#include "Scene/UI/LayoutElement.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    // Unity の Layout Element はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(LayoutElement, "UI", ClassId::Script, SDENGINE_FIELD(enabled), SDENGINE_FIELD(ignore_layout),
                       SDENGINE_FIELD(min_width), SDENGINE_FIELD(min_height), SDENGINE_FIELD(preferred_width),
                       SDENGINE_FIELD(preferred_height), SDENGINE_FIELD(flexible_width),
                       SDENGINE_FIELD(flexible_height))
}

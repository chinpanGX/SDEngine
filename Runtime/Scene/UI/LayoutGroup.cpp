#include "pch.h"
#include "Scene/UI/LayoutGroup.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(LayoutChildAlignment, UpperLeft, UpperCenter, UpperRight, MiddleLeft, MiddleCenter, MiddleRight,
                  LowerLeft, LowerCenter, LowerRight)

    // Unity の Layout Group はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(HorizontalLayoutGroup, "UI", ClassId::Script, SDENGINE_LINEAR_LAYOUT_GROUP_FIELDS)
    SDENGINE_COMPONENT(VerticalLayoutGroup, "UI", ClassId::Script, SDENGINE_LINEAR_LAYOUT_GROUP_FIELDS)
}

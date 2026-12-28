#include "pch.h"
#include "Scene/UI/ContentSizeFitter.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(ContentFitMode, Unconstrained, MinSize, PreferredSize)

    // Unity の Content Size Fitter はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(ContentSizeFitter, "UI", ClassId::Script, SDENGINE_FIELD(enabled),
                       SDENGINE_FIELD(horizontal_fit), SDENGINE_FIELD(vertical_fit))
}

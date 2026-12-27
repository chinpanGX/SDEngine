#include "pch.h"
#include "Scene/UI/RectTransform.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(RectTransform, "UI", ClassId::RectTransform, SDENGINE_FIELD(anchor_min),
                       SDENGINE_FIELD(anchor_max), SDENGINE_FIELD(anchored_position), SDENGINE_FIELD(size_delta),
                       SDENGINE_FIELD(pivot))
}

#include "pch.h"
#include "Scene/UI/Canvas.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(CanvasRenderMode, ScreenSpaceOverlay, WorldSpace)

    SDENGINE_COMPONENT(Canvas, "UI", ClassId::Canvas, SDENGINE_FIELD(enabled), SDENGINE_FIELD(render_mode),
                       SDENGINE_FIELD(sorting_order, .display_name = "Sort Order"))
}

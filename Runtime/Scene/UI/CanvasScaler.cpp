#include "pch.h"
#include "Scene/UI/CanvasScaler.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(CanvasScaleMode, ConstantPixelSize, ScaleWithScreenSize)

    // Unity の CanvasScaler はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(CanvasScaler, "UI", ClassId::Script, SDENGINE_FIELD(enabled), SDENGINE_FIELD(ui_scale_mode),
                       SDENGINE_FIELD(reference_resolution,
                                      .visible_if = FieldCondition::Equals("uiScaleMode", "ScaleWithScreenSize")),
                       SDENGINE_FIELD(match_width_or_height, .range = FieldRange{0.0f, 1.0f}, .display_name = "Match",
                                      .visible_if = FieldCondition::Equals("uiScaleMode", "ScaleWithScreenSize")))
}

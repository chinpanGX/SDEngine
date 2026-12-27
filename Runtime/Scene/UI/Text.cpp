#include "pch.h"
#include "Scene/UI/Text.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(TextHorizontalAlignment, Left, Center, Right)
    SDENGINE_ENUM(TextVerticalAlignment, Top, Middle, Bottom)
    SDENGINE_ENUM(TextOverflow, Overflow, Truncate, Ellipsis)

    // Unity の Text はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(Text, "UI", ClassId::Script, SDENGINE_FIELD(enabled), SDENGINE_FIELD(text, .multiline = true),
                       SDENGINE_FIELD(font, .asset_type = "Font"), SDENGINE_FIELD(font_size, .min = 0.0f),
                       SDENGINE_FIELD(color, .show_alpha = true), SDENGINE_FIELD(horizontal_alignment),
                       SDENGINE_FIELD(vertical_alignment), SDENGINE_FIELD(wrap), SDENGINE_FIELD(overflow),
                       SDENGINE_FIELD(line_spacing, .min = 0.0f), SDENGINE_FIELD(raycast_target))
}

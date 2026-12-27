#include "pch.h"
#include "Scene/UI/Image.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(ImageType, Simple, Sliced, Filled)
    SDENGINE_ENUM(ImageFillMethod, Horizontal, Vertical, Radial360)
    SDENGINE_ENUM(ImageFillOrigin, Bottom, Right, Top, Left)

    // Unity の Image はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(
        Image, "UI", ClassId::Script, SDENGINE_FIELD(enabled),
        SDENGINE_FIELD(sprite, .display_name = "Source Image", .asset_type = "Texture"),
        SDENGINE_FIELD(color, .show_alpha = true), SDENGINE_FIELD(raycast_target),
        SDENGINE_FIELD(type, .display_name = "Image Type"),
        // Sliced と、画像の無い Image では比率を保つ描き方が効かないので、欄を出さない（Unity と同じ）。
        SDENGINE_FIELD(preserve_aspect,
                       .visible_if = FieldCondition::And({FieldCondition::In("type", {"Simple", "Filled"}),
                                                          FieldCondition::NotEquals("sprite", nullptr)})),
        SDENGINE_FIELD(border_left, .min = 0.0f, .visible_if = FieldCondition::Equals("type", "Sliced")),
        SDENGINE_FIELD(border_bottom, .min = 0.0f, .visible_if = FieldCondition::Equals("type", "Sliced")),
        SDENGINE_FIELD(border_right, .min = 0.0f, .visible_if = FieldCondition::Equals("type", "Sliced")),
        SDENGINE_FIELD(border_top, .min = 0.0f, .visible_if = FieldCondition::Equals("type", "Sliced")),
        SDENGINE_FIELD(fill_method, .visible_if = FieldCondition::Equals("type", "Filled")),
        SDENGINE_FIELD(fill_origin, .visible_if = FieldCondition::Equals("type", "Filled")),
        SDENGINE_FIELD(fill_amount, .range = FieldRange{0.0f, 1.0f},
                       .visible_if = FieldCondition::Equals("type", "Filled")),
        SDENGINE_FIELD(fill_clockwise, .visible_if = FieldCondition::Equals("type", "Filled")))
}

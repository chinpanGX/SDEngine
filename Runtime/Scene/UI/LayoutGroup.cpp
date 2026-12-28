#include "pch.h"
#include "Scene/UI/LayoutGroup.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(LayoutChildAlignment, UpperLeft, UpperCenter, UpperRight, MiddleLeft, MiddleCenter, MiddleRight,
                  LowerLeft, LowerCenter, LowerRight)
    SDENGINE_ENUM(GridCorner, UpperLeft, UpperRight, LowerLeft, LowerRight)
    SDENGINE_ENUM(GridAxis, Horizontal, Vertical)
    SDENGINE_ENUM(GridConstraint, Flexible, FixedColumnCount, FixedRowCount)

    // Unity の Layout Group はスクリプトなので、クラス ID も同じにする。
    SDENGINE_COMPONENT(HorizontalLayoutGroup, "UI", ClassId::Script, SDENGINE_LINEAR_LAYOUT_GROUP_FIELDS)
    SDENGINE_COMPONENT(VerticalLayoutGroup, "UI", ClassId::Script, SDENGINE_LINEAR_LAYOUT_GROUP_FIELDS)
    SDENGINE_COMPONENT(GridLayoutGroup, "UI", ClassId::Script, SDENGINE_FIELD(enabled), SDENGINE_FIELD(padding_left),
                       SDENGINE_FIELD(padding_right), SDENGINE_FIELD(padding_top), SDENGINE_FIELD(padding_bottom),
                       SDENGINE_FIELD(cell_size), SDENGINE_FIELD(spacing), SDENGINE_FIELD(start_corner),
                       SDENGINE_FIELD(start_axis), SDENGINE_FIELD(child_alignment), SDENGINE_FIELD(constraint),
                       SDENGINE_FIELD(constraint_count,
                                      .visible_if = FieldCondition::NotEquals("constraint", "Flexible")))
}

#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 番号は Unity の TextAnchor と同じ。
    enum class LayoutChildAlignment : uint32_t
    {
        UpperLeft = 0,
        UpperCenter = 1,
        UpperRight = 2,
        MiddleLeft = 3,
        MiddleCenter = 4,
        MiddleRight = 5,
        LowerLeft = 6,
        LowerCenter = 7,
        LowerRight = 8,
    };

    // Grid の 1 番目の子を置く角。番号は Unity と同じ。
    enum class GridCorner : uint32_t
    {
        UpperLeft = 0,
        UpperRight = 1,
        LowerLeft = 2,
        LowerRight = 3,
    };

    // Grid が先に並べる向き。番号は Unity と同じ。
    enum class GridAxis : uint32_t
    {
        Horizontal = 0,
        Vertical = 1,
    };

    // Grid の列か行の数の決め方。番号は Unity と同じ。
    enum class GridConstraint : uint32_t
    {
        Flexible = 0,
        FixedColumnCount = 1,
        FixedRowCount = 2,
    };

    // Layout Group に共通の項目。単独では登録しない。
    struct LayoutGroupSettings
    {
        bool enabled = true;
        int32_t padding_left = 0;
        int32_t padding_right = 0;
        int32_t padding_top = 0;
        int32_t padding_bottom = 0;
        LayoutChildAlignment child_alignment = LayoutChildAlignment::UpperLeft;
    };

    // 1 列に並べる Layout Group に共通の項目。Control Child Size の既定は、Unity の Add Component と同じ偽。
    struct LinearLayoutGroupSettings : LayoutGroupSettings
    {
        float spacing = 0.0f;
        bool child_control_width = false;
        bool child_control_height = false;
        bool child_force_expand_width = true;
        bool child_force_expand_height = true;
    };

    // 子を左から右へ並べる。1 つのエンティティに Vertical もあるときは、こちらだけを使う。
    struct HorizontalLayoutGroup : LinearLayoutGroupSettings
    {
    };

    // 子を上から下へ並べる。
    struct VerticalLayoutGroup : LinearLayoutGroupSettings
    {
    };

    // 子を格子に並べる。子の大きさは、いつも Cell Size。1 つのエンティティに、有効な Horizontal か Vertical も
    // あるときは使わない。
    struct GridLayoutGroup : LayoutGroupSettings
    {
        Vector2 cell_size{100.0f, 100.0f};
        Vector2 spacing;
        GridCorner start_corner = GridCorner::UpperLeft;
        GridAxis start_axis = GridAxis::Horizontal;
        GridConstraint constraint = GridConstraint::Flexible;
        // Constraint が Flexible でないときの、列か行の数。1 より小さい値は 1 とみなす。
        int32_t constraint_count = 2;
    };
}

// 1 列に並べる Layout Group のフィールド。型の SDENGINE_COMPONENT の引数に書く。
#define SDENGINE_LINEAR_LAYOUT_GROUP_FIELDS                                                                            \
    SDENGINE_FIELD(enabled), SDENGINE_FIELD(padding_left), SDENGINE_FIELD(padding_right), SDENGINE_FIELD(padding_top), \
        SDENGINE_FIELD(padding_bottom), SDENGINE_FIELD(spacing), SDENGINE_FIELD(child_alignment),                      \
        SDENGINE_FIELD(child_control_width), SDENGINE_FIELD(child_control_height),                                     \
        SDENGINE_FIELD(child_force_expand_width), SDENGINE_FIELD(child_force_expand_height)

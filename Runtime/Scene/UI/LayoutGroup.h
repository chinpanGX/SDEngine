#pragma once

#include <cstdint>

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
}

// 1 列に並べる Layout Group のフィールド。型の SDENGINE_COMPONENT の引数に書く。
#define SDENGINE_LINEAR_LAYOUT_GROUP_FIELDS                                                                            \
    SDENGINE_FIELD(enabled), SDENGINE_FIELD(padding_left), SDENGINE_FIELD(padding_right), SDENGINE_FIELD(padding_top), \
        SDENGINE_FIELD(padding_bottom), SDENGINE_FIELD(spacing), SDENGINE_FIELD(child_alignment),                      \
        SDENGINE_FIELD(child_control_width), SDENGINE_FIELD(child_control_height),                                     \
        SDENGINE_FIELD(child_force_expand_width), SDENGINE_FIELD(child_force_expand_height)

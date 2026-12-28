#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    enum class SelectableVisualState : uint8_t
    {
        Normal,
        Highlighted,
        Pressed,
        Disabled,
    };

    // 部品の状態（ランタイム専用。保存しない、エディタに送らない）。UiSelectableSystem が付けて、消す。
    struct SelectableState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        SelectableVisualState visual_state = SelectableVisualState::Normal;
        // このフレームに押された。1 フレームだけ真。
        bool is_clicked = false;
        // このフレームに、操作で値が変わった。Toggle、Slider、Scrollbar が書く。
        bool is_changed_by_user = false;
        Color fade_from{1.0f, 1.0f, 1.0f, 1.0f};
        Color fade_to{1.0f, 1.0f, 1.0f, 1.0f};
        Color current_color{1.0f, 1.0f, 1.0f, 1.0f};
        float fade_elapsed = 0.0f;
        // 色を 1 回でも決めたか。初めは補間しない。
        bool has_color = false;
    };

    // このフレームに押されたか。部品でないエンティティでは偽（Entity::Read は、持っていないと止まるため）。
    // 読むシステムは、登録に .after = {"PlayInputSystem"} を付ける。
    [[nodiscard]] inline bool WasClicked(Entity entity)
    {
        return entity.IsValid() && entity.Has<SelectableState>() && entity.Read<SelectableState>().is_clicked;
    }

    // このフレームに、操作で値が変わったか。部品でないエンティティでは偽。
    [[nodiscard]] inline bool WasChangedByUser(Entity entity)
    {
        return entity.IsValid() && entity.Has<SelectableState>() && entity.Read<SelectableState>().is_changed_by_user;
    }
}

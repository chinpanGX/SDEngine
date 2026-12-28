#pragma once

#include <array>
#include <cmath>
#include <optional>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    // Scroll Rect の動きの状態（ランタイム専用。保存しない、エディタに送らない）。
    // UiScrollSystem が付けて、消す。UiLayoutSystem が、位置と範囲を決める。
    struct ScrollRectState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // content の、保存した位置からのずれ。
        Vector2 offset;
        Vector2 previous_offset;
        // UI の単位 / 秒。
        Vector2 velocity;
        // 枠の局所座標。offset を含む。枠より小さい軸は、枠の大きさまで広げてある。
        UiRect content_bounds;
        UiRect view_rect;
        // 最後の配置で、content と枠を使えたか。
        bool has_bounds = false;
        // 最後の配置で決めた枠。has_bounds が偽なら空。
        Guid view_entity;
        Vector2 normalized_position;
        // スクリプトが書いた位置。次の配置で使い、空にする。
        std::array<std::optional<float>, 2> requested;
        // 左を押した Scroll Rect。離すまで真。まだドラッグとは限らない。
        bool is_pressed = false;
        // 描画の解像度の px。
        Vector2 press_screen_position;
        // 枠の局所座標。
        Vector2 drag_start_cursor;
        Vector2 drag_start_offset;
        bool is_dragging = false;
        // このフレームに、ホイールで動いた。
        bool is_scrolling = false;
    };

    // 最後の配置での位置。左下が (0, 0)、右上が (1, 1)。スクロールできない軸は 0。
    // 無効なエンティティと、ScrollRectState が無いときは (0, 0)。
    [[nodiscard]] inline Vector2 GetScrollPosition(Entity entity)
    {
        return entity.IsValid() && entity.Has<ScrollRectState>() ? entity.Read<ScrollRectState>().normalized_position
                                                                 : Vector2{};
    }

    // 位置を書く。同じフレームの配置に出る。書けたら真。
    // 無効なエンティティ、ScrollRectState が無いとき、有限でない値は偽で、何も変えない。
    // ScrollRect を足した直後は、次のフレームの Initialization まで ScrollRectState が無い。
    [[nodiscard]] inline bool SetScrollPosition(Entity entity, Vector2 position)
    {
        if (!entity.IsValid() || !entity.Has<ScrollRectState>() || !std::isfinite(position.x) ||
            !std::isfinite(position.y))
        {
            return false;
        }
        entity.Get<ScrollRectState>().requested = {position.x, position.y};
        return true;
    }
}

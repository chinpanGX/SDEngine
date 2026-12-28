#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 中身が端を超えたときの動き。保存の値は、Unity の ScrollRect.MovementType に合わせる。
    enum class ScrollMovementType : uint32_t
    {
        // 端で止めない。
        Unrestricted = 0,
        // 端を超えたあと、端へ戻る。
        Elastic = 1,
        // 端で止める。
        Clamped = 2,
    };

    // 中身を、マウスのドラッグとホイールで動かす。再生中だけ反応する。
    // 動かした量は ScrollRectState に入れる。content の Rect Transform は変えない。
    struct ScrollRect
    {
        bool enabled = true;
        // Rect Transform を持つ子孫。
        EntityRef content;
        // Rect Transform を持つ子孫。空なら、自分の四角を枠にする。
        EntityRef viewport;
        bool horizontal = true;
        bool vertical = true;
        ScrollMovementType movement_type = ScrollMovementType::Elastic;
        // 端へ戻る時間の目安（秒）。Elastic のときだけ使う。
        float elasticity = 0.1f;
        bool inertia = true;
        // 1 秒後に残る速さの割合。inertia が真のときだけ使う。
        float deceleration_rate = 0.135f;
        // ホイール 1 目盛りの移動量（UI の単位）。負は逆向き。
        float scroll_sensitivity = 1.0f;
        // 位置を示す棒。同じ Canvas にあれば、子孫でなくてもよい。
        EntityRef horizontal_scrollbar;
        EntityRef vertical_scrollbar;
    };
}

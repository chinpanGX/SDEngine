#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // UI の四角の置き方（名前と意味は Unity と同じ）。Transform と同じエンティティに並べて付ける。
    // 位置の X と Y はここから決まり、Transform の Local Position は Z だけを使う。回転と拡大は Transform の値。
    struct RectTransform
    {
        // 親の四角の中の割合（0 が左下、1 が右上）。min と max が同じなら点、違えば親に合わせて伸びる。
        Vector2 anchor_min{0.5f, 0.5f};
        Vector2 anchor_max{0.5f, 0.5f};
        // アンカーから見た pivot の位置。
        Vector2 anchored_position;
        // アンカーの四角の大きさに足す大きさ。アンカーが点なら、大きさそのもの。
        Vector2 size_delta{100.0f, 100.0f};
        // 自分の四角の中の割合。回転と拡大の中心。
        Vector2 pivot{0.5f, 0.5f};
    };
}

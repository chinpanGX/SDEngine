#pragma once

#include <cstdint>

#include "Core/Math.h"
#include "Scene/UI/RectTransform.h"

namespace SDEngine::EditorLink
{
    // つまみの種類。アンカーは x、y の順に、anchor_min と anchor_max のどちらを動かすかを表す。
    enum class UiHandle : uint8_t
    {
        None,
        Left,
        Right,
        Top,
        Bottom,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight,
        Inside,
        AnchorMinMin,
        AnchorMaxMin,
        AnchorMinMax,
        AnchorMaxMax,
        AnchorAll,
    };

    // ドラッグを始めたときの値。
    struct UiDragStart
    {
        Scene::RectTransform value;
        // 要素の大きさ（UI の単位）。
        Float2 size;
        // 親の大きさ（UI の単位）。アンカーのドラッグだけが使う。
        Float2 parent_size;
        Float4 rotation{0, 0, 0, 1};
        Float3 scale{1, 1, 1};
    };

    // ドラッグの結果の値。いつも開始の値から計算する（前の結果に足すと、丸めの誤差がたまるため）。
    // delta は、辺と角と内側では要素の局所座標（UI の単位）、アンカーでは親の局所座標での、押した点からの差。
    // 辺と角は、反対の辺が動かない。大きさは 0 より小さくならない。
    [[nodiscard]] Scene::RectTransform ApplyUiDrag(const UiDragStart& start, UiHandle handle, const Float2& delta);
}

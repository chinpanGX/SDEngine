#pragma once

#include <cstdint>

#include "Core/Math.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutResult.h"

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
    // driven は、並べる部品が決める値の印。印のある値は、開始の値のままにする（次の配置の計算で上書きされるため）。
    // 大きさの印がある軸は、辺と角を動かしても位置を変えない。
    // アンカーの印（Slider や Scrollbar がアンカーを決めている）があると、アンカーのつまみを動かしても値を変えない。
    [[nodiscard]] Scene::RectTransform ApplyUiDrag(const UiDragStart& start, UiHandle handle, const Float2& delta,
                                                   Scene::UiDrivenFlags driven = Scene::UiDrivenFlags::None);

    // つまみを出すか。動かせる値が 1 つも無いつまみは出さない。描画と当たりの判定が、同じ条件を使う。
    // 辺は、動く軸の大きさが決められると出さない。角は、両方の軸の大きさが決められると出さない。
    // 内側は、両方の軸の位置が決められると出さない。アンカーは、どちらかの軸の位置が決められると出さない。
    // アンカーは、部品がアンカーを決めているときも出さない（保存した値の所に出て、四角とずれるため）。
    [[nodiscard]] bool IsUiHandleShown(UiHandle handle, Scene::UiDrivenFlags driven) noexcept;
}

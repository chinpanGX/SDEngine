#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include <DirectXMath.h>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"
#include "Scene/Transform.h"
#include "Scene/UI/ContentSizeFitter.h"
#include "Scene/UI/LayoutElement.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/LayoutGroupMath.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    // 1 つの根の Canvas の下の要素。配列は前順（親が、いつも子より前）に並ぶ。
    struct UiLayoutNode
    {
        Entity entity;
        // nodes の添字。根の Canvas は自分。
        uint32_t parent = 0;
        // 部分木の終わりの次。次の兄弟の添字になる。
        uint32_t subtree_end = 0;
        bool has_rect = false;
        bool is_self_active = true;
        // 根からここまでが全部アクティブ。
        bool is_active = true;
        // 子を並べる Layout Group がある。根の Canvas のほかは、Rect Transform の無いものを除く。
        bool has_group = false;
        bool is_group_vertical = false;
        // Layout Group が Grid。このときは group の代わりに grid を使う。
        bool is_group_grid = false;
        // 親の Layout Group が並べる子。
        bool is_layout_child = false;
        bool has_element = false;
        // 計算の途中でコンポーネントを足しても参照が切れないように、写しを持つ。
        LinearLayoutGroupSettings group;
        GridLayoutGroup grid;
        LayoutElement element;
        // 軸ごとの Content Size Fitter の値。効かないとき（無効、根の Canvas、Rect Transform 無し）は Unconstrained。
        std::array<ContentFitMode, 2> fit{ContentFitMode::Unconstrained, ContentFitMode::Unconstrained};
        // UiDrivenAnchors を入れたあとの写し。
        RectTransform value;
        Transform transform;
        // pivot が原点。
        UiRect rect;
        // 親の pivot から見た、自分の pivot。
        Vector2 position;
        DirectX::XMFLOAT4X4 world{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        // 子孫に渡す、切り取る四角。先祖の Rect Mask 2D と、自分の Rect Mask 2D の重なり。座標は根の Canvas の面。
        bool has_child_clip = false;
        UiRect child_clip;
        // 自分の Min、Preferred、Flexible。親の Control Child Size か、自分の Content Size Fitter が使う軸だけに入る。
        std::array<UiAxisSizes, 2> sizes;
        // 自分の Layout Group の合計。
        std::array<UiAxisSizes, 2> group_totals;
        // 部品が決めた値の印。値を割り当てた所で付ける。
        UiDrivenFlags driven = UiDrivenFlags::None;
        // 祖先のどれかの幅か高さを、部品が決めている。書く段で、親から順に決まる。
        bool is_parent_size_driven = false;
    };

    // nodes の添字の範囲。end は、終わりの次。
    struct UiNodeRange
    {
        uint32_t begin = 0;
        uint32_t end = 0;
    };

    // 並べる子の一覧と、結果の入れ物。使い回して、定常状態ではヒープを確保しない。
    struct UiLayoutScratch
    {
        std::vector<uint32_t> indices;
        std::vector<UiAxisChild> children;
        std::vector<UiAxisPlacement> placements;

        void Reserve(uint32_t count);
    };

    // range は 1 つの部分木で、その中だけを計算する。軸は 0 が X、1 が Y。
    // 呼ぶ順は、AggregateAxis(0)、AssignAxis(0)、AggregateAxis(1)、AssignAxis(1)。
    // Text の高さは、割り当てた幅で折り返して決まるので、X を先に済ませる。

    // 子から親へ、Min、Preferred、Flexible を集める。Layout Group も Content Size Fitter
    // も無い範囲では、呼ばなくてよい。
    void AggregateAxis(std::span<UiLayoutNode> nodes, UiNodeRange range, int32_t axis, UiLayoutScratch& scratch);
    // 親から子へ、四角と位置を決める。range の先頭が根の Canvas なら、その四角は呼ぶ側が先に入れる。
    // ほかの要素なら、範囲の外の親の四角とアンカーから決め直す。親の Layout Group が並べる子は、先頭にしない。
    void AssignAxis(std::span<UiLayoutNode> nodes, UiNodeRange range, int32_t axis, UiLayoutScratch& scratch);
}

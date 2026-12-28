#include "pch.h"

#include "EditorLink/UiRectDrag.h"

#include <algorithm>

namespace SDEngine::EditorLink
{
    namespace
    {
        // 軸ごとに、どの辺が動くか。
        enum class Edge : uint8_t
        {
            None,
            // 左か下。
            Low,
            // 右か上。
            High,
        };

        // 軸ごとに、どのアンカーが動くか。
        enum class Anchor : uint8_t
        {
            None,
            Min,
            Max,
            Both,
        };

        struct HandleAxes
        {
            Edge x = Edge::None;
            Edge y = Edge::None;
        };

        [[nodiscard]] HandleAxes GetEdges(UiHandle handle)
        {
            switch (handle)
            {
            case UiHandle::Left:
                return {Edge::Low, Edge::None};
            case UiHandle::Right:
                return {Edge::High, Edge::None};
            case UiHandle::Top:
                return {Edge::None, Edge::High};
            case UiHandle::Bottom:
                return {Edge::None, Edge::Low};
            case UiHandle::TopLeft:
                return {Edge::Low, Edge::High};
            case UiHandle::TopRight:
                return {Edge::High, Edge::High};
            case UiHandle::BottomLeft:
                return {Edge::Low, Edge::Low};
            case UiHandle::BottomRight:
                return {Edge::High, Edge::Low};
            default:
                return {};
            }
        }

        // 1 つの軸の辺を動かす。新しい大きさを size_delta に入れ、Pivot が動く量（局所座標）を返す。
        // 反対の辺を止めるので、Pivot は、大きさの変化に Pivot の割合を掛けた分だけ動く。
        [[nodiscard]] float MoveEdge(Edge edge, float size, float pivot, float delta, float& size_delta)
        {
            if (edge == Edge::None)
            {
                return 0.0f;
            }
            const float new_size = std::max(0.0f, edge == Edge::High ? size + delta : size - delta);
            const float change = new_size - size;
            size_delta += change;
            return edge == Edge::High ? pivot * change : -(1.0f - pivot) * change;
        }

        // 1 つの軸のアンカーを動かす。四角が動かないように、anchored_position と size_delta を直す。
        void MoveAnchor(Anchor anchor, float size, float parent_size, float pivot, float delta, float& anchor_min,
                        float& anchor_max, float& anchored_position, float& size_delta)
        {
            // 親の大きさが 0 のときは、割合に直せないので動かさない。
            if (anchor == Anchor::None || !(parent_size > 0.0f))
            {
                return;
            }
            const float step = delta / parent_size;
            float new_min = anchor_min;
            float new_max = anchor_max;
            if (anchor == Anchor::Both)
            {
                new_min = std::clamp(anchor_min + step, 0.0f, 1.0f);
                new_max = std::clamp(anchor_max + step, 0.0f, 1.0f);
            }
            else if (anchor == Anchor::Min)
            {
                new_min = std::clamp(anchor_min + step, 0.0f, anchor_max);
            }
            else
            {
                new_max = std::clamp(anchor_max + step, anchor_min, 1.0f);
            }
            // 変わらない軸の値を、丸めで動かさない。
            if (new_min == anchor_min && new_max == anchor_max)
            {
                return;
            }
            const float position = parent_size * (anchor_min + (anchor_max - anchor_min) * pivot) + anchored_position;
            size_delta = size - (new_max - new_min) * parent_size;
            anchored_position = position - parent_size * (new_min + (new_max - new_min) * pivot);
            anchor_min = new_min;
            anchor_max = new_max;
        }

        // 部品が決める値を、開始の値に戻す。
        [[nodiscard]] Scene::RectTransform KeepDrivenValues(const Scene::RectTransform& start,
                                                            Scene::RectTransform result, Scene::UiDrivenFlags driven)
        {
            using Scene::UiDrivenFlags;
            if (Scene::HasAny(driven, UiDrivenFlags::Width))
            {
                result.size_delta.x = start.size_delta.x;
            }
            if (Scene::HasAny(driven, UiDrivenFlags::Height))
            {
                result.size_delta.y = start.size_delta.y;
            }
            if (Scene::HasAny(driven, UiDrivenFlags::PositionX))
            {
                result.anchored_position.x = start.anchored_position.x;
                result.anchor_min.x = start.anchor_min.x;
                result.anchor_max.x = start.anchor_max.x;
            }
            if (Scene::HasAny(driven, UiDrivenFlags::PositionY))
            {
                result.anchored_position.y = start.anchored_position.y;
                result.anchor_min.y = start.anchor_min.y;
                result.anchor_max.y = start.anchor_max.y;
            }
            return result;
        }
    }

    bool IsUiHandleShown(UiHandle handle, Scene::UiDrivenFlags driven) noexcept
    {
        using Scene::UiDrivenFlags;
        const bool is_width_driven = Scene::HasAny(driven, UiDrivenFlags::Width);
        const bool is_height_driven = Scene::HasAny(driven, UiDrivenFlags::Height);
        const bool is_x_driven = Scene::HasAny(driven, UiDrivenFlags::PositionX);
        const bool is_y_driven = Scene::HasAny(driven, UiDrivenFlags::PositionY);
        switch (handle)
        {
        case UiHandle::None:
            return false;
        case UiHandle::Left:
        case UiHandle::Right:
            return !is_width_driven;
        case UiHandle::Top:
        case UiHandle::Bottom:
            return !is_height_driven;
        case UiHandle::Inside:
            return !(is_x_driven && is_y_driven);
        case UiHandle::AnchorMinMin:
        case UiHandle::AnchorMaxMin:
        case UiHandle::AnchorMinMax:
        case UiHandle::AnchorMaxMax:
        case UiHandle::AnchorAll:
            // 部品が決めたアンカーは保存した値と違うので、印を出すと、四角とずれた所に出る。
            return !(is_x_driven || is_y_driven || Scene::HasAny(driven, UiDrivenFlags::Anchors));
        default:
            return !(is_width_driven && is_height_driven);
        }
    }

    Scene::RectTransform ApplyUiDrag(const UiDragStart& start, UiHandle handle, const Float2& delta,
                                     Scene::UiDrivenFlags driven)
    {
        Scene::RectTransform result = start.value;
        if (handle == UiHandle::None)
        {
            return result;
        }

        if (handle >= UiHandle::AnchorMinMin)
        {
            // 動かしても、次の配置の計算で部品のアンカーに戻る。位置と大きさだけが変わって、四角がずれる。
            if (Scene::HasAny(driven, Scene::UiDrivenFlags::Anchors))
            {
                return result;
            }
            Anchor x = Anchor::Both;
            Anchor y = Anchor::Both;
            if (handle != UiHandle::AnchorAll)
            {
                x = handle == UiHandle::AnchorMinMin || handle == UiHandle::AnchorMinMax ? Anchor::Min : Anchor::Max;
                y = handle == UiHandle::AnchorMinMin || handle == UiHandle::AnchorMaxMin ? Anchor::Min : Anchor::Max;
            }
            MoveAnchor(x, start.size.x, start.parent_size.x, result.pivot.x, delta.x, result.anchor_min.x,
                       result.anchor_max.x, result.anchored_position.x, result.size_delta.x);
            MoveAnchor(y, start.size.y, start.parent_size.y, result.pivot.y, delta.y, result.anchor_min.y,
                       result.anchor_max.y, result.anchored_position.y, result.size_delta.y);
            return KeepDrivenValues(start.value, result, driven);
        }

        // Pivot が動く量（要素の局所座標）。
        Float3 pivot_move{delta.x, delta.y, 0.0f};
        if (handle != UiHandle::Inside)
        {
            const HandleAxes edges = GetEdges(handle);
            // 大きさを部品が決める軸は、辺を引いても大きさが変わらない。位置だけが動かないように、動きを 0 にする。
            const float delta_x = Scene::HasAny(driven, Scene::UiDrivenFlags::Width) ? 0.0f : delta.x;
            const float delta_y = Scene::HasAny(driven, Scene::UiDrivenFlags::Height) ? 0.0f : delta.y;
            pivot_move.x = MoveEdge(edges.x, start.size.x, result.pivot.x, delta_x, result.size_delta.x);
            pivot_move.y = MoveEdge(edges.y, start.size.y, result.pivot.y, delta_y, result.size_delta.y);
        }
        // anchored_position は親の空間の値なので、要素の拡大と回転を掛けて親の空間に直す。
        const Float3 scaled{pivot_move.x * start.scale.x, pivot_move.y * start.scale.y, 0.0f};
        const Float3 moved = TransformPoint(scaled, MakeRotation(start.rotation));
        result.anchored_position.x += moved.x;
        result.anchored_position.y += moved.y;
        return KeepDrivenValues(start.value, result, driven);
    }
}

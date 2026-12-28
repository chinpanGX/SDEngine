#include "pch.h"
#include "Scene/UI/UiLayoutScroll.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <string_view>

#include "Core/Log.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/TransformMath.h"
#include "Scene/UI/ScrollMath.h"
#include "Scene/UI/ScrollRectState.h"
#include "Scene/UI/Scrollbar.h"
#include "Scene/UI/SliderMath.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiLayoutMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 中身と枠の大きさの差がこれ以下の軸は、同じ大きさとみなす（丸めの差で割らないため）。
        constexpr float SCROLLABLE_EPSILON = 0.01f;
        // スクリプトが書いた位置との差がこれ以下なら、動かさない。
        constexpr float REQUEST_EPSILON = 0.01f;
        // これより遅くなったら止める（UI の単位 / 秒）。
        constexpr float MIN_SPEED = 1.0f;
        // ホイールで動かしているあいだは、端への戻りを遅くする。
        constexpr float SCROLLING_ELASTICITY_SCALE = 3.0f;
        // ドラッグの速さを、今の速さへ近づける割合（1 秒あたり）。
        constexpr float DRAG_VELOCITY_RATE = 10.0f;

        [[nodiscard]] bool IsFinite(const Vector2& value) noexcept
        {
            return std::isfinite(value.x) && std::isfinite(value.y);
        }

        [[nodiscard]] float FiniteOrZero(float value) noexcept
        {
            return std::isfinite(value) ? value : 0.0f;
        }

        [[nodiscard]] DirectX::XMFLOAT4X4 MakeLocalMatrix(const UiLayoutNode& node, Vector2 offset)
        {
            return ComposeLocalMatrix(
                node.transform.local_scale, node.transform.local_rotation,
                {node.position.x + offset.x, node.position.y + offset.y, node.transform.local_position.z});
        }

        // index の要素の子の空間から、祖先の ancestor の空間へ移す行列。
        [[nodiscard]] DirectX::XMFLOAT4X4 MakeMatrixToAncestor(std::span<const UiLayoutNode> nodes, uint32_t index,
                                                               uint32_t ancestor)
        {
            DirectX::XMFLOAT4X4 matrix = ComposeLocalMatrix({1.0f, 1.0f, 1.0f}, {}, {});
            for (; index != ancestor; index = nodes[index].parent)
            {
                matrix = MultiplyMatrices(matrix, MakeLocalMatrix(nodes[index], {}));
            }
            return matrix;
        }

        // 中身の範囲を、枠の局所座標で求める。
        class ContentArea
        {
          public:
            ContentArea(std::span<const UiLayoutNode> nodes, uint32_t scroll, uint32_t view, uint32_t content)
                : content(nodes[content]), view_rect(nodes[view].rect),
                  parent_matrix(MakeMatrixToAncestor(nodes, nodes[content].parent, scroll))
            {
                this->view_space.world = MakeMatrixToAncestor(nodes, view, scroll);
            }

            [[nodiscard]] const UiRect& GetViewRect() const noexcept
            {
                return this->view_rect;
            }

            // 枠がつぶれているか、有限でなければ空。
            [[nodiscard]] std::optional<UiRect> FindBounds(Vector2 offset) const
            {
                const DirectX::XMFLOAT4X4 matrix =
                    MultiplyMatrices(MakeLocalMatrix(this->content, offset), this->parent_matrix);
                const UiRect& rect = this->content.rect;
                const Vector2 far_corner{rect.min.x + rect.size.x, rect.min.y + rect.size.y};
                const std::array<Vector2, 4> corners = {rect.min, Vector2{far_corner.x, rect.min.y},
                                                        Vector2{rect.min.x, far_corner.y}, far_corner};
                Vector2 min;
                Vector2 max;
                for (size_t index = 0; index < corners.size(); ++index)
                {
                    const Vector2 corner = corners[index];
                    const std::optional<Vector2> point =
                        CanvasToLocal(this->view_space, {corner.x * matrix._11 + corner.y * matrix._21 + matrix._41,
                                                         corner.x * matrix._12 + corner.y * matrix._22 + matrix._42});
                    if (!point || !IsFinite(*point))
                    {
                        return std::nullopt;
                    }
                    min = index == 0 ? *point : Vector2{std::min(min.x, point->x), std::min(min.y, point->y)};
                    max = index == 0 ? *point : Vector2{std::max(max.x, point->x), std::max(max.y, point->y)};
                }
                UiRect bounds{min, {max.x - min.x, max.y - min.y}};
                for (int32_t axis = 0; axis < 2; ++axis)
                {
                    // 枠より小さい中身は、Pivot を中心に広げる。端へ引き寄せないため。
                    const float excess = AxisOf(this->view_rect.size, axis) - AxisOf(bounds.size, axis);
                    if (excess > 0.0f)
                    {
                        AxisOf(bounds.min, axis) -= excess * AxisOf(this->content.value.pivot, axis);
                        AxisOf(bounds.size, axis) = AxisOf(this->view_rect.size, axis);
                    }
                }
                return IsFinite(bounds.min) && IsFinite(bounds.size) ? std::optional(bounds) : std::nullopt;
            }

          private:
            const UiLayoutNode& content;
            UiRect view_rect;
            DirectX::XMFLOAT4X4 parent_matrix;
            // CanvasToLocal に渡すための入れ物。world だけを使う。
            UiLayoutResult view_space;
        };

        // 1 つの要素につき 1 回だけ書く。
        void WarnOnce(std::unordered_set<Guid, GuidHash>& warned, Entity entity, std::string_view message)
        {
            if (warned.insert(entity.GetGuid()).second)
            {
                LogWarning("UI", std::format("{}: {}", message,
                                             entity.Has<EntityInfo>() ? std::string_view(entity.Read<EntityInfo>().name)
                                                                      : ""));
            }
        }

        // 部分木の中の、guid の要素。自分は含めない。
        [[nodiscard]] std::optional<uint32_t> FindDescendant(std::span<const UiLayoutNode> nodes, uint32_t root,
                                                             const Guid& guid)
        {
            for (uint32_t index = root + 1; index < nodes[root].subtree_end; ++index)
            {
                if (nodes[index].entity.GetGuid() == guid)
                {
                    return index;
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] uint32_t FindView(std::span<const UiLayoutNode> nodes, uint32_t scroll, const Guid& viewport)
        {
            if (viewport == Guid{})
            {
                return scroll;
            }
            const std::optional<uint32_t> found = FindDescendant(nodes, scroll, viewport);
            return found && nodes[*found].has_rect ? *found : scroll;
        }

        [[nodiscard]] std::optional<uint32_t> FindContent(Scene& scene, std::span<const UiLayoutNode> nodes,
                                                          uint32_t scroll, uint32_t view, const Guid& content,
                                                          std::unordered_set<Guid, GuidHash>& warned)
        {
            const std::optional<Entity> entity = scene.FindEntity(content);
            if (!entity || !entity->Has<RectTransform>())
            {
                return std::nullopt;
            }
            const std::optional<uint32_t> found = FindDescendant(nodes, scroll, content);
            // 枠を含む中身を動かすと、枠も一緒に動く。
            if (found && !(*found <= view && view < nodes[*found].subtree_end))
            {
                return found;
            }
            WarnOnce(warned, nodes[scroll].entity,
                     "Scroll Rect の Content は、Scroll Rect の子孫で、枠を含まないものにする");
            return std::nullopt;
        }

        // 足した直後のフレームは、まだ状態が無いので飛ばす。
        template <typename Callback> void ForEachScrollbar(std::span<const UiLayoutNode> nodes, Callback&& callback)
        {
            for (uint32_t index = 0; index < nodes.size(); ++index)
            {
                const Entity entity = nodes[index].entity;
                if (entity.Has<Scrollbar>() && entity.Has<ScrollbarState>())
                {
                    callback(index, entity);
                }
            }
        }

        // 1 つの Scroll Rect の、位置の計算。
        struct ScrollStep
        {
            const ScrollRect& scroll;
            ScrollRectState& state;
            const ContentArea& area;

            // offset を変えて、範囲を求め直す。有限でなければ、変えずに止める。
            void SetOffset(int32_t axis, float value) const
            {
                Vector2 offset = this->state.offset;
                AxisOf(offset, axis) = value;
                const std::optional<UiRect> bounds =
                    std::isfinite(value) ? this->area.FindBounds(offset) : std::nullopt;
                if (!bounds)
                {
                    AxisOf(this->state.velocity, axis) = 0.0f;
                    return;
                }
                this->state.offset = offset;
                this->state.content_bounds = *bounds;
            }

            // 中身のうち、枠からはみ出す大きさ。スクロールできない軸は 0。
            [[nodiscard]] float FindHiddenSize(int32_t axis) const
            {
                const float hidden =
                    AxisOf(this->state.content_bounds.size, axis) - AxisOf(this->state.view_rect.size, axis);
                return hidden > SCROLLABLE_EPSILON ? hidden : 0.0f;
            }

            void ApplyRequest(int32_t axis) const
            {
                std::optional<float>& request = this->state.requested[static_cast<size_t>(axis)];
                const float hidden = this->FindHiddenSize(axis);
                if (request && hidden > 0.0f)
                {
                    const float move = AxisOf(this->state.view_rect.min, axis) - *request * hidden -
                                       AxisOf(this->state.content_bounds.min, axis);
                    if (std::abs(move) > REQUEST_EPSILON)
                    {
                        this->SetOffset(axis, AxisOf(this->state.offset, axis) + move);
                        AxisOf(this->state.velocity, axis) = 0.0f;
                    }
                }
                request.reset();
            }

            [[nodiscard]] float FindOverflow(int32_t axis) const
            {
                return FindScrollOverflow(this->scroll, this->state.content_bounds, this->state.view_rect, axis);
            }

            // 端への戻りと、離したあとの流れ。
            void Advance(int32_t axis, float delta) const
            {
                if (!(axis == 0 ? this->scroll.horizontal : this->scroll.vertical))
                {
                    // 軸を有効に戻したときに、前の速さで動き出さないようにする。
                    AxisOf(this->state.velocity, axis) = 0.0f;
                    return;
                }
                float velocity = AxisOf(this->state.velocity, axis);
                float offset = AxisOf(this->state.offset, axis);
                const float overflow = this->FindOverflow(axis);
                if (this->scroll.movement_type == ScrollMovementType::Elastic && overflow != 0.0f)
                {
                    const float time = std::max(FiniteOrZero(this->scroll.elasticity), 0.0f) *
                                       (this->state.is_scrolling ? SCROLLING_ELASTICITY_SCALE : 1.0f);
                    offset = SmoothDamp(offset, offset + overflow, velocity, time, delta);
                    velocity = std::abs(velocity) < MIN_SPEED ? 0.0f : velocity;
                }
                else if (this->scroll.inertia)
                {
                    velocity *= std::pow(std::clamp(FiniteOrZero(this->scroll.deceleration_rate), 0.0f, 1.0f), delta);
                    velocity = std::abs(velocity) < MIN_SPEED ? 0.0f : velocity;
                    offset += velocity * delta;
                }
                else
                {
                    velocity = 0.0f;
                }
                if (!std::isfinite(velocity) || !std::isfinite(offset))
                {
                    velocity = 0.0f;
                    offset = AxisOf(this->state.offset, axis);
                }
                AxisOf(this->state.velocity, axis) = velocity;
                if (offset != AxisOf(this->state.offset, axis))
                {
                    this->SetOffset(axis, offset);
                }
                if (this->scroll.movement_type == ScrollMovementType::Clamped)
                {
                    const float outside = this->FindOverflow(axis);
                    if (outside != 0.0f)
                    {
                        this->SetOffset(axis, AxisOf(this->state.offset, axis) + outside);
                    }
                }
            }

            void TrackDragVelocity(int32_t axis, float delta) const
            {
                const float current =
                    (AxisOf(this->state.offset, axis) - AxisOf(this->state.previous_offset, axis)) / delta;
                float& velocity = AxisOf(this->state.velocity, axis);
                velocity = FiniteOrZero(velocity + (current - velocity) * std::min(delta * DRAG_VELOCITY_RATE, 1.0f));
            }
        };

        void StopMoving(ScrollRectState& state)
        {
            state.velocity = {};
            state.is_pressed = false;
            state.is_dragging = false;
        }

        void ClearBounds(ScrollRectState& state)
        {
            StopMoving(state);
            state.has_bounds = false;
            state.view_entity = {};
            state.normalized_position = {};
            state.requested = {};
        }

        // 参照が指す棒。この Canvas の下に無ければ空。
        [[nodiscard]] std::optional<Entity> FindScrollbar(Scene& scene, std::span<const UiLayoutNode> nodes,
                                                          const Guid& guid, UiScrollbarWarnings& warnings)
        {
            const std::optional<Entity> bar = scene.FindEntity(guid);
            if (!bar || !bar->Has<Scrollbar>() || !bar->Has<ScrollbarState>())
            {
                return std::nullopt;
            }
            if (std::ranges::any_of(nodes, [&](const UiLayoutNode& node) { return node.entity.GetGuid() == guid; }))
            {
                return bar;
            }
            WarnOnce(warnings.other_canvas, *bar, "Scroll Rect の Scrollbar は、同じ Canvas の中のものにする");
            return std::nullopt;
        }

        // 先につないだものがあれば偽。
        [[nodiscard]] bool ConnectScrollbar(Entity bar, UiScrollbarWarnings& warnings)
        {
            ScrollbarState& state = bar.Get<ScrollbarState>();
            if (state.is_connected)
            {
                WarnOnce(warnings.shared, bar,
                         "Scrollbar は、1 つの Scroll Rect の 1 つの軸だけで使う。先のものだけにつなぐ");
                return false;
            }
            state.is_connected = true;
            return true;
        }

        // 操作かスクリプトが書いた value を、位置の指定にする。
        void RequestScrollbarValue(Entity bar, const Guid& scroll, int32_t axis, ScrollRectState& state)
        {
            const ScrollbarState& bar_state = bar.Read<ScrollbarState>();
            const float value = bar.Read<Scrollbar>().value;
            std::optional<float>& request = state.requested[static_cast<size_t>(axis)];
            // つないだ直後は、棒の古い値で中身を動かさない。位置を直に書いたときは、そちらを使う。
            if (bar_state.applied_scroll_rect == scroll && bar_state.applied_axis == axis &&
                value != bar_state.applied_value && !request)
            {
                request = ClampScrollRatio(value, 0.0f);
            }
        }

        // 決まった位置と長さを、棒に返す。
        void ShowOnScrollbar(Entity bar, const Guid& scroll, int32_t axis, const ScrollStep& step, UiPlayMode mode)
        {
            const float position = ClampScrollRatio(AxisOf(step.state.normalized_position, axis), 0.0f);
            ScrollbarState& state = bar.Get<ScrollbarState>();
            state.shown_value = position;
            state.shown_size = ComputeScrollbarSize(AxisOf(step.state.content_bounds.size, axis),
                                                    AxisOf(step.state.view_rect.size, axis), step.FindOverflow(axis));
            if (mode == UiPlayMode::Stopped)
            {
                // 保存する値を変えない。
                return;
            }
            if (bar.Read<Scrollbar>().size != state.shown_size)
            {
                bar.Get<Scrollbar>().size = state.shown_size;
            }
            const float hidden = step.FindHiddenSize(axis);
            const float value = bar.Read<Scrollbar>().value;
            // 丸めの差で、値を毎フレーム書き換えない。
            const bool is_same =
                value == position || (hidden > 0.0f && std::abs(position - value) * hidden <= REQUEST_EPSILON);
            if (!is_same)
            {
                bar.Get<Scrollbar>().value = position;
            }
            state.applied_value = bar.Read<Scrollbar>().value;
            state.applied_scroll_rect = scroll;
            state.applied_axis = axis;
            state.shown_value = ClampScrollRatio(state.applied_value, 0.0f);
        }

        void UpdateScrollRect(Scene& scene, std::span<UiLayoutNode> nodes, uint32_t index, const UiScrollFrame& frame,
                              std::unordered_set<Guid, GuidHash>& warned, UiScrollbarWarnings& scrollbar_warnings)
        {
            const Entity entity = nodes[index].entity;
            const ScrollRect& scroll = entity.Read<ScrollRect>();
            ScrollRectState& state = entity.Get<ScrollRectState>();
            if (frame.mode == UiPlayMode::Stopped)
            {
                state = ScrollRectState{};
            }
            std::array<std::optional<Entity>, 2> bars = {
                FindScrollbar(scene, nodes, scroll.horizontal_scrollbar.guid, scrollbar_warnings),
                FindScrollbar(scene, nodes, scroll.vertical_scrollbar.guid, scrollbar_warnings)};
            const uint32_t view = FindView(nodes, index, scroll.viewport.guid);
            const std::optional<uint32_t> content =
                nodes[view].has_rect ? FindContent(scene, nodes, index, view, scroll.content.guid, warned)
                                     : std::nullopt;
            if (!content)
            {
                ClearBounds(state);
                return;
            }
            const ContentArea area(nodes, index, view, *content);
            const std::optional<UiRect> bounds = area.FindBounds(state.offset);
            if (!bounds || !IsFinite(area.GetViewRect().min) || !IsFinite(area.GetViewRect().size))
            {
                ClearBounds(state);
                return;
            }
            state.content_bounds = *bounds;
            state.view_rect = area.GetViewRect();
            state.has_bounds = true;
            state.view_entity = nodes[view].entity.GetGuid();

            const bool is_enabled = scroll.enabled && nodes[index].is_active;
            if (!is_enabled)
            {
                StopMoving(state);
            }
            const ScrollStep step{scroll, state, area};
            const bool advances = frame.mode == UiPlayMode::Playing && frame.delta_seconds > 0.0f && is_enabled;
            for (int32_t axis = 0; axis < 2; ++axis)
            {
                std::optional<Entity>& bar = bars[static_cast<size_t>(axis)];
                const bool can_connect = is_enabled && (axis == 0 ? scroll.horizontal : scroll.vertical);
                if (bar && !(can_connect && ConnectScrollbar(*bar, scrollbar_warnings)))
                {
                    bar.reset();
                }
                if (bar)
                {
                    RequestScrollbarValue(*bar, entity.GetGuid(), axis, state);
                }
                step.ApplyRequest(axis);
                if (advances && !state.is_dragging)
                {
                    step.Advance(axis, frame.delta_seconds);
                }
                else if (advances && scroll.inertia)
                {
                    step.TrackDragVelocity(axis, frame.delta_seconds);
                }
            }
            for (int32_t axis = 0; axis < 2; ++axis)
            {
                const float hidden = step.FindHiddenSize(axis);
                AxisOf(state.normalized_position, axis) =
                    hidden > 0.0f
                        ? (AxisOf(state.view_rect.min, axis) - AxisOf(state.content_bounds.min, axis)) / hidden
                        : 0.0f;
                if (const std::optional<Entity>& bar = bars[static_cast<size_t>(axis)])
                {
                    ShowOnScrollbar(*bar, entity.GetGuid(), axis, step, frame.mode);
                }
            }
            state.previous_offset = state.offset;
            nodes[*content].position.x += state.offset.x;
            nodes[*content].position.y += state.offset.y;
        }
    }

    float FindScrollOverflow(const ScrollRect& scroll, const UiRect& content_bounds, const UiRect& view_rect,
                             int32_t axis) noexcept
    {
        if (scroll.movement_type == ScrollMovementType::Unrestricted ||
            !(axis == 0 ? scroll.horizontal : scroll.vertical))
        {
            return 0.0f;
        }
        return CalculateScrollOverflow(AxisOf(content_bounds.min, axis), AxisOf(content_bounds.size, axis),
                                       AxisOf(view_rect.min, axis), AxisOf(view_rect.size, axis), axis);
    }

    void UpdateScrollRects(Scene& scene, std::span<UiLayoutNode> nodes, const UiScrollFrame& frame,
                           std::unordered_set<Guid, GuidHash>& warned, UiScrollbarWarnings& scrollbar_warnings)
    {
        ForEachScrollbar(nodes, [&frame](uint32_t, Entity bar) {
            ScrollbarState& state = bar.Get<ScrollbarState>();
            if (frame.mode == UiPlayMode::Stopped)
            {
                state = ScrollbarState{};
            }
            state.is_connected = false;
        });
        for (uint32_t index = 0; index < nodes.size(); ++index)
        {
            const Entity entity = nodes[index].entity;
            // 足した直後のフレームは、まだ状態が無い。
            if (entity.Has<ScrollRect>() && entity.Has<ScrollRectState>())
            {
                UpdateScrollRect(scene, nodes, index, frame, warned, scrollbar_warnings);
            }
        }
        ForEachScrollbar(nodes, [](uint32_t, Entity bar) {
            ScrollbarState& state = bar.Get<ScrollbarState>();
            if (!state.is_connected)
            {
                state.shown_value = ClampScrollRatio(bar.Read<Scrollbar>().value, 0.0f);
                state.shown_size = ClampScrollRatio(bar.Read<Scrollbar>().size, 1.0f);
                // つなぎ直したときに、離れていたあいだの値で中身を動かさない。
                state.applied_scroll_rect = Guid{};
            }
        });
    }

    void LayoutScrollbars(Scene& scene, std::span<UiLayoutNode> nodes, UiLayoutScratch& scratch,
                          UiScrollbarWarnings& scrollbar_warnings)
    {
        ForEachScrollbar(nodes, [&](uint32_t index, Entity bar) {
            const Scrollbar& scrollbar = bar.Read<Scrollbar>();
            ScrollbarState& state = bar.Get<ScrollbarState>();
            state.handle_entity = Guid{};
            const std::optional<Entity> entity = scene.FindEntity(scrollbar.handle_rect.guid);
            if (!entity || !entity->Has<RectTransform>())
            {
                return;
            }
            const std::optional<uint32_t> handle = FindDescendant(nodes, index, entity->GetGuid());
            if (!handle)
            {
                WarnOnce(scrollbar_warnings.handle, bar, "Scrollbar の Handle Rect は、Scrollbar の子孫にする");
                return;
            }
            state.handle_entity = entity->GetGuid();
            UiLayoutNode& node = nodes[*handle];
            // 位置は、親の Layout Group が決めている。
            if (node.is_layout_child)
            {
                return;
            }
            const HandleAnchors anchors =
                ComputeHandleAnchors(state.shown_value, state.shown_size, IsReversed(scrollbar.direction));
            const int32_t axis = IsVertical(scrollbar.direction) ? 1 : 0;
            AxisOf(node.value.anchor_min, axis) = anchors.min;
            AxisOf(node.value.anchor_max, axis) = anchors.max;
            AxisOf(node.value.anchor_min, 1 - axis) = 0.0f;
            AxisOf(node.value.anchor_max, 1 - axis) = 1.0f;
            node.driven |= UiDrivenFlags::Anchors;
            // 幅の合計はアンカーで変わらない。高さは、文字の折り返しで幅から決まるので、集め直す。
            const UiNodeRange range{*handle, node.subtree_end};
            AssignAxis(nodes, range, 0, scratch);
            AggregateAxis(nodes, range, 1, scratch);
            AssignAxis(nodes, range, 1, scratch);
        });
    }
}

#include "pch.h"

#include "EditorLink/UiHandles.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <imgui.h>

#include "EditorLink/UiPicking.h"
#include "RenderPipeline/Camera.h"
#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // 角の並び。
        constexpr uint32_t BOTTOM_LEFT = 0;
        constexpr uint32_t BOTTOM_RIGHT = 1;
        constexpr uint32_t TOP_LEFT = 2;
        constexpr uint32_t TOP_RIGHT = 3;
        constexpr uint32_t CORNER_COUNT = 4;

        struct Edge
        {
            uint32_t from;
            uint32_t to;
            UiHandle handle;
        };

        constexpr std::array<Edge, 4> EDGES = {{{BOTTOM_LEFT, BOTTOM_RIGHT, UiHandle::Bottom},
                                                {TOP_LEFT, TOP_RIGHT, UiHandle::Top},
                                                {BOTTOM_LEFT, TOP_LEFT, UiHandle::Left},
                                                {BOTTOM_RIGHT, TOP_RIGHT, UiHandle::Right}}};
        constexpr std::array<UiHandle, CORNER_COUNT> CORNER_HANDLES = {UiHandle::BottomLeft, UiHandle::BottomRight,
                                                                       UiHandle::TopLeft, UiHandle::TopRight};
        // 角と同じ並び（x が min か max、y が min か max）。
        constexpr std::array<UiHandle, CORNER_COUNT> ANCHOR_HANDLES = {UiHandle::AnchorMinMin, UiHandle::AnchorMaxMin,
                                                                       UiHandle::AnchorMinMax, UiHandle::AnchorMaxMax};

        // ビューの空間（カメラが原点、+Z が前）からビューの px へ。
        struct ViewProjector
        {
            ViewProjector(const RenderPipeline::Camera& camera, uint32_t width_, uint32_t height_)
                : view(camera.GetViewMatrix()), near_plane(camera.near_plane), width(static_cast<float>(width_)),
                  height(static_cast<float>(height_))
            {
                this->tan_half = std::tan(camera.fov_y * 0.5f);
                this->aspect = this->height > 0.0f ? this->width / this->height : 1.0f;
            }

            [[nodiscard]] Float3 ToView(const Float3& world_point) const
            {
                return TransformPoint(world_point, this->view);
            }

            // near より手前の点だけに使う。
            [[nodiscard]] Float2 ToPixel(const Float3& view_point) const
            {
                return {(view_point.x / (view_point.z * this->tan_half * this->aspect) * 0.5f + 0.5f) * this->width,
                        (0.5f - view_point.y / (view_point.z * this->tan_half) * 0.5f) * this->height};
            }

            [[nodiscard]] std::optional<Float2> Project(const Float3& world_point) const
            {
                const Float3 view_point = this->ToView(world_point);
                if (!(view_point.z > this->near_plane))
                {
                    return std::nullopt;
                }
                return this->ToPixel(view_point);
            }

            // 線分を、カメラの手前の面で切ってから px に直す。全部が後ろなら false。
            [[nodiscard]] bool ProjectSegment(const Float3& from, const Float3& to, Float2& from_pixel,
                                              Float2& to_pixel) const
            {
                Float3 a = this->ToView(from);
                Float3 b = this->ToView(to);
                const bool a_front = a.z > this->near_plane;
                const bool b_front = b.z > this->near_plane;
                if (!a_front && !b_front)
                {
                    return false;
                }
                if (a_front != b_front)
                {
                    const float t = (this->near_plane - a.z) / (b.z - a.z);
                    // 切った点を、面の少し手前に置く（ちょうど面の上では、px に直すときに 0 で割るため）。
                    const Float3 cut{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, this->near_plane * 1.001f};
                    (a_front ? b : a) = cut;
                }
                from_pixel = this->ToPixel(a);
                to_pixel = this->ToPixel(b);
                return true;
            }

            Matrix4x4 view;
            float near_plane;
            float width;
            float height;
            float tan_half = 1.0f;
            float aspect = 1.0f;
        };

        // 四角の 4 つの角（Scene View のワールド）。
        [[nodiscard]] std::array<Float3, CORNER_COUNT> GetWorldCorners(const Scene::UiLayoutResult& layout,
                                                                       const CanvasToWorld& canvas_to_world)
        {
            const Scene::UiRect& rect = layout.rect;
            const float left = rect.min.x;
            const float bottom = rect.min.y;
            const float right = rect.min.x + rect.size.x;
            const float top = rect.min.y + rect.size.y;
            return {UiLocalToWorld(layout, canvas_to_world, {left, bottom}),
                    UiLocalToWorld(layout, canvas_to_world, {right, bottom}),
                    UiLocalToWorld(layout, canvas_to_world, {left, top}),
                    UiLocalToWorld(layout, canvas_to_world, {right, top})};
        }

        // 判定と描画が共有する、ビューの px の点。
        struct HandlePoints
        {
            // 角が 1 つでもカメラの後ろにあると false（つまみを出さない）。
            bool valid = false;
            std::array<Float2, CORNER_COUNT> corners;
            bool anchors_visible = false;
            std::array<Float2, CORNER_COUNT> anchors;
            // 4 つのアンカーの角が同じ点のとき、その点に出す中心の印。
            bool anchor_center_visible = false;
            Float2 anchor_center;
        };

        [[nodiscard]] HandlePoints ComputeHandlePoints(const UiHandleView& view, const ViewProjector& projector)
        {
            HandlePoints points;
            // つぶれている要素は、局所座標に戻せないので、つかませない。
            if (IsUiFlat(*view.element, view.canvas_to_world))
            {
                return points;
            }
            const std::array<Float3, CORNER_COUNT> canvas_corners =
                GetWorldCorners(*view.element, view.canvas_to_world);
            for (uint32_t index = 0; index < CORNER_COUNT; ++index)
            {
                const std::optional<Float2> pixel = projector.Project(canvas_corners[index]);
                if (!pixel)
                {
                    return points;
                }
                points.corners[index] = *pixel;
            }
            points.valid = true;

            if (view.parent == nullptr)
            {
                return points;
            }
            const Scene::UiRect& parent = view.parent->rect;
            const Vector2& anchor_min = view.value->anchor_min;
            const Vector2& anchor_max = view.value->anchor_max;
            const float xs[2] = {parent.min.x + anchor_min.x * parent.size.x,
                                 parent.min.x + anchor_max.x * parent.size.x};
            const float ys[2] = {parent.min.y + anchor_min.y * parent.size.y,
                                 parent.min.y + anchor_max.y * parent.size.y};
            for (uint32_t index = 0; index < CORNER_COUNT; ++index)
            {
                const uint32_t x_index = index % 2;
                const uint32_t y_index = index / 2;
                const std::optional<Float2> pixel =
                    projector.Project(UiLocalToWorld(*view.parent, view.canvas_to_world, {xs[x_index], ys[y_index]}));
                if (!pixel)
                {
                    return points;
                }
                // 画面は Y が下なので、下の印は +、上の印は − にずらす。
                points.anchors[index] = {pixel->x + (x_index == 0 ? -UI_ANCHOR_OFFSET : UI_ANCHOR_OFFSET),
                                         pixel->y + (y_index == 0 ? UI_ANCHOR_OFFSET : -UI_ANCHOR_OFFSET)};
                if (index == 0)
                {
                    points.anchor_center = *pixel;
                }
            }
            points.anchors_visible = IsUiHandleShown(UiHandle::AnchorAll, view.element->driven);
            points.anchor_center_visible = anchor_min == anchor_max;
            return points;
        }

        [[nodiscard]] bool IsNear(const Float2& a, float x, float y)
        {
            const float dx = a.x - x;
            const float dy = a.y - y;
            return dx * dx + dy * dy <= UI_HANDLE_HIT_RADIUS * UI_HANDLE_HIT_RADIUS;
        }

        [[nodiscard]] bool IsNearSegment(const Float2& a, const Float2& b, float x, float y)
        {
            const float abx = b.x - a.x;
            const float aby = b.y - a.y;
            const float length_squared = abx * abx + aby * aby;
            const float t = length_squared > 0.0f
                                ? std::clamp(((x - a.x) * abx + (y - a.y) * aby) / length_squared, 0.0f, 1.0f)
                                : 0.0f;
            return IsNear({a.x + abx * t, a.y + aby * t}, x, y);
        }

        [[nodiscard]] ImU32 ToImColor(const RenderPipeline::OverlayColor8& color)
        {
            return IM_COL32(color.r, color.g, color.b, color.a);
        }

        [[nodiscard]] ImVec2 ToImVec(const Float2& point)
        {
            return {point.x, point.y};
        }
    }

    std::optional<UiHandleView> MakeUiHandleView(Scene::Scene& scene, const Guid& guid)
    {
        const auto entity = scene.FindEntity(guid);
        if (!entity || !entity->Has<Scene::UiLayoutResult>() || !entity->Has<Scene::RectTransform>())
        {
            return std::nullopt;
        }
        UiHandleView view;
        view.element = &entity->Read<Scene::UiLayoutResult>();
        view.value = &entity->Read<Scene::RectTransform>();
        view.canvas_to_world = FindCanvasToWorld(scene, *view.element);
        if (entity->Has<Scene::Parent>())
        {
            const auto parent = scene.FindEntity(entity->Read<Scene::Parent>().parent);
            if (parent && parent->Has<Scene::UiLayoutResult>())
            {
                const Scene::UiLayoutResult& parent_layout = parent->Read<Scene::UiLayoutResult>();
                if (parent_layout.rect.size.x > 0.0f && parent_layout.rect.size.y > 0.0f)
                {
                    view.parent = &parent_layout;
                }
            }
        }
        return view;
    }

    UiHandle HitTestUiHandles(const UiHandleView& view, const RenderPipeline::Camera& camera, uint32_t width,
                              uint32_t height, float x, float y)
    {
        if (width == 0 || height == 0)
        {
            return UiHandle::None;
        }
        const HandlePoints points = ComputeHandlePoints(view, ViewProjector(camera, width, height));
        if (!points.valid)
        {
            return UiHandle::None;
        }
        for (uint32_t index = 0; index < CORNER_COUNT; ++index)
        {
            if (IsUiHandleShown(CORNER_HANDLES[index], view.element->driven) && IsNear(points.corners[index], x, y))
            {
                return CORNER_HANDLES[index];
            }
        }
        if (points.anchors_visible)
        {
            for (uint32_t index = 0; index < CORNER_COUNT; ++index)
            {
                if (IsNear(points.anchors[index], x, y))
                {
                    return ANCHOR_HANDLES[index];
                }
            }
            if (points.anchor_center_visible && IsNear(points.anchor_center, x, y))
            {
                return UiHandle::AnchorAll;
            }
        }
        for (const Edge& edge : EDGES)
        {
            if (IsUiHandleShown(edge.handle, view.element->driven) &&
                IsNearSegment(points.corners[edge.from], points.corners[edge.to], x, y))
            {
                return edge.handle;
            }
        }
        const std::optional<Float2> local =
            ScreenToUiLocal(*view.element, view.canvas_to_world, camera, width, height, x, y);
        const Scene::UiRect& rect = view.element->rect;
        if (IsUiHandleShown(UiHandle::Inside, view.element->driven) && local && local->x >= rect.min.x &&
            local->y >= rect.min.y && local->x <= rect.min.x + rect.size.x && local->y <= rect.min.y + rect.size.y)
        {
            return UiHandle::Inside;
        }
        return UiHandle::None;
    }

    void DrawUiHandles(ImDrawList& draw_list, const UiHandleView& view, const RenderPipeline::Camera& camera,
                       uint32_t width, uint32_t height)
    {
        const HandlePoints points = ComputeHandlePoints(view, ViewProjector(camera, width, height));
        if (!points.valid)
        {
            return;
        }
        if (points.anchors_visible)
        {
            const ImU32 anchor_color = ToImColor(RenderPipeline::UI_ANCHOR_COLOR);
            for (const Float2& anchor : points.anchors)
            {
                draw_list.AddCircleFilled(ToImVec(anchor), UI_ANCHOR_RADIUS, anchor_color);
            }
            if (points.anchor_center_visible)
            {
                draw_list.AddCircleFilled(ToImVec(points.anchor_center), UI_ANCHOR_RADIUS, anchor_color);
            }
        }
        const ImU32 fill = ToImColor(RenderPipeline::UI_HANDLE_COLOR);
        const ImU32 border = ToImColor(RenderPipeline::SELECTION_OUTLINE_COLOR);
        const float half = UI_HANDLE_SIZE * 0.5f;
        const auto draw_handle = [&](UiHandle handle, const Float2& center) {
            if (!IsUiHandleShown(handle, view.element->driven))
            {
                return;
            }
            const ImVec2 min{center.x - half, center.y - half};
            const ImVec2 max{center.x + half, center.y + half};
            draw_list.AddRectFilled(min, max, fill);
            draw_list.AddRect(min, max, border, 0.0f, 0, 1.0f);
        };
        for (const Edge& edge : EDGES)
        {
            const Float2& from = points.corners[edge.from];
            const Float2& to = points.corners[edge.to];
            draw_handle(edge.handle, {(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f});
        }
        for (uint32_t index = 0; index < CORNER_COUNT; ++index)
        {
            draw_handle(CORNER_HANDLES[index], points.corners[index]);
        }
    }

    void DrawUiOutline(ImDrawList& draw_list, const Scene::UiLayoutResult& result, const CanvasToWorld& canvas_to_world,
                       const RenderPipeline::OverlayColor8& color, float thickness,
                       const RenderPipeline::Camera& camera, uint32_t width, uint32_t height)
    {
        const ViewProjector projector(camera, width, height);
        const std::array<Float3, CORNER_COUNT> corners = GetWorldCorners(result, canvas_to_world);
        const ImU32 line_color = ToImColor(color);
        for (const Edge& edge : EDGES)
        {
            Float2 from;
            Float2 to;
            if (projector.ProjectSegment(corners[edge.from], corners[edge.to], from, to))
            {
                draw_list.AddLine(ToImVec(from), ToImVec(to), line_color, thickness);
            }
        }
    }

    void DrawUiOverlay(ImDrawList& draw_list, Scene::Scene& scene, std::span<const Guid> selection,
                       const std::optional<Guid>& handle_target, const RenderPipeline::Camera& camera, uint32_t width,
                       uint32_t height)
    {
        if (width == 0 || height == 0)
        {
            return;
        }
        scene.ForEach<Scene::Canvas>([&](Scene::Entity entity) {
            if (!entity.Has<Scene::UiLayoutResult>())
            {
                return;
            }
            const Scene::UiLayoutResult& layout = entity.Read<Scene::UiLayoutResult>();
            // 入れ子の Canvas は、板を持たない。
            if (layout.canvas == entity.GetGuid())
            {
                DrawUiOutline(draw_list, layout, FindCanvasToWorld(scene, layout),
                              RenderPipeline::UI_CANVAS_OUTLINE_COLOR, 1.0f, camera, width, height);
            }
        });
        for (const Guid& guid : selection)
        {
            const auto entity = scene.FindEntity(guid);
            if (entity && entity->Has<Scene::UiLayoutResult>())
            {
                const Scene::UiLayoutResult& layout = entity->Read<Scene::UiLayoutResult>();
                DrawUiOutline(draw_list, layout, FindCanvasToWorld(scene, layout),
                              RenderPipeline::SELECTION_OUTLINE_COLOR, 2.0f, camera, width, height);
            }
        }
        if (handle_target)
        {
            if (const std::optional<UiHandleView> view = MakeUiHandleView(scene, *handle_target))
            {
                DrawUiHandles(draw_list, *view, camera, width, height);
            }
        }
    }
}

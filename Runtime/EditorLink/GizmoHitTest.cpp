#include "pch.h"

#include "EditorLink/GizmoHitTest.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include <imgui.h>
#include <ImGuizmo.h>

#include "EditorLink/GizmoMath.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // ImGuizmo の、軸の当たりの始まり（軸の長さに対する割合）と、平面の四角の範囲（ImGuizmo.cpp の値）。
        constexpr float AXIS_HIT_START = 0.1f;
        constexpr float PLANE_QUAD_MIN = 0.5f;
        constexpr float PLANE_QUAD_MAX = 0.8f;
        // 回転の輪の半径（ギズモの大きさに対する割合）と、画面に向く輪の大きさ（画面の高さに対する割合）。
        constexpr float ROTATION_RING_FACTOR = 1.2f;
        constexpr float SCREEN_RING_HEIGHT_FACTOR = 0.06f;
        constexpr float CENTER_SQUARE_HALF_PIXELS = 10.0f;
        constexpr float RING_HIT_PIXELS = 8.0f;
        // ギズモの大きさ（クリップ空間の長さ。ImGuizmo の既定の mGizmoSizeClipSpace）。
        constexpr float GIZMO_SIZE_CLIP_SPACE = 0.1f;

        // クリップ空間の座標（w で割る）。w が 0 に近いときは割らない（ImGuizmo と同じ）。
        struct Clip
        {
            float x = 0;
            float y = 0;
            float w = 0;
        };

        Clip ToClip(const Matrix4x4& view_projection, const Float3& world)
        {
            const auto& m = view_projection.m;
            Clip clip;
            clip.x = world.x * m[0][0] + world.y * m[1][0] + world.z * m[2][0] + m[3][0];
            clip.y = world.x * m[0][1] + world.y * m[1][1] + world.z * m[2][1] + m[3][1];
            clip.w = world.x * m[0][3] + world.y * m[1][3] + world.z * m[2][3] + m[3][3];
            return clip;
        }

        // 世界の点の画面の座標（物理ピクセル。左上が原点）。カメラの後ろ（w <= 0）は false。
        bool ToScreen(const Matrix4x4& view_projection, uint32_t width, uint32_t height, const Float3& world,
                      Float2& screen)
        {
            const Clip clip = ToClip(view_projection, world);
            if (clip.w <= 1e-6f)
            {
                return false;
            }
            screen.x = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(width);
            screen.y = (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(height);
            return true;
        }

        float DistanceToSegment(const Float2& point, const Float2& a, const Float2& b)
        {
            const float abx = b.x - a.x;
            const float aby = b.y - a.y;
            const float length_squared = abx * abx + aby * aby;
            float t = 0.0f;
            if (length_squared > 1e-12f)
            {
                t = std::clamp(((point.x - a.x) * abx + (point.y - a.y) * aby) / length_squared, 0.0f, 1.0f);
            }
            const float dx = point.x - (a.x + abx * t);
            const float dy = point.y - (a.y + aby * t);
            return std::sqrt(dx * dx + dy * dy);
        }
    }

    float ComputeGizmoScreenFactor(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height,
                                   const Float3& position)
    {
        if (width == 0 || height == 0)
        {
            return 1.0f;
        }
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view_projection = camera.GetViewProjectionMatrix(aspect);
        const Matrix4x4 rotation = MakeRotation(camera.rotation);
        const Float3 right = Row(rotation, 0);
        Clip start = ToClip(view_projection, position);
        Clip end = ToClip(view_projection, Add(position, right));
        const auto divide = [](Clip& clip) {
            if (std::abs(clip.w) > FLT_EPSILON)
            {
                clip.x /= clip.w;
                clip.y /= clip.w;
            }
        };
        divide(start);
        divide(end);
        float dx = end.x - start.x;
        float dy = end.y - start.y;
        if (aspect < 1.0f)
        {
            dx *= aspect;
        }
        else
        {
            dy /= aspect;
        }
        const float length = std::sqrt(dx * dx + dy * dy);
        return length > 1e-12f ? GIZMO_SIZE_CLIP_SPACE / length : 1.0f;
    }

    GizmoScreenPoints ComputeGizmoScreenPoints(const Matrix4x4& gizmo, bool local_axes,
                                               const RenderPipeline::Camera& camera, uint32_t width, uint32_t height)
    {
        GizmoScreenPoints points;
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view_projection = camera.GetViewProjectionMatrix(aspect);
        const Float3 position = Row(gizmo, 3);
        if (!ToScreen(view_projection, width, height, position, points.center))
        {
            return points;
        }
        const float factor = ComputeGizmoScreenFactor(camera, width, height, position);
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            // Global の移動と回転は、世界の軸。ほかは、ギズモの行列の軸（拡大縮小は、いつも Local）。
            const Float3 direction =
                local_axes ? Normalize(Row(gizmo, axis), {}, NORMALIZE_EPSILON)
                           : Float3{axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f, axis == 2 ? 1.0f : 0.0f};
            if (!ToScreen(view_projection, width, height,
                          Add(position, Scale(direction, factor * GizmoController::AXIS_GRAB_FRACTION)),
                          points.axes[axis]))
            {
                return points;
            }
        }
        points.visible = true;
        return points;
    }

    bool IsOverGizmoHandle(const Matrix4x4& gizmo, GizmoTool tool, bool local_axes,
                           const RenderPipeline::Camera& camera, uint32_t width, uint32_t height, float x, float y)
    {
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view_projection = camera.GetViewProjectionMatrix(aspect);
        const Float3 position = Row(gizmo, 3);
        Float2 center;
        if (!ToScreen(view_projection, width, height, position, center))
        {
            return false;
        }
        const Float2 mouse = {x, y};
        const float factor = ComputeGizmoScreenFactor(camera, width, height, position);
        Float3 axes[3];
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            axes[axis] = local_axes ? Normalize(Row(gizmo, axis), {}, NORMALIZE_EPSILON)
                                    : Float3{axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f, axis == 2 ? 1.0f : 0.0f};
        }

        if (tool == GizmoTool::Rotate)
        {
            // 画面に向く輪。
            const float screen_distance = std::hypot(x - center.x, y - center.y);
            const float ring = SCREEN_RING_HEIGHT_FACTOR * static_cast<float>(height);
            if (std::abs(screen_distance - ring) < 4.0f)
            {
                return true;
            }
            // 軸ごとの輪。マウスの光線が輪の平面に当たる点を、輪の上の最も近い点（理想の位置）に寄せ、画面で近いか見る。
            float ray_origin[3];
            float ray_direction[3];
            const Matrix4x4 view = camera.GetViewMatrix();
            const Matrix4x4 projection = camera.GetProjectionMatrix(aspect);
            ImGuizmo::ComputeMouseRay(&view.m[0][0], &projection.m[0][0], ImVec2(x, y), ImVec2(0.0f, 0.0f),
                                      ImVec2(static_cast<float>(width), static_cast<float>(height)), ray_origin,
                                      ray_direction);
            const Float3 origin = {ray_origin[0], ray_origin[1], ray_origin[2]};
            const Float3 direction = {ray_direction[0], ray_direction[1], ray_direction[2]};
            const Float3 forward = Row(MakeRotation(camera.rotation), 2);
            const float center_depth = Dot(Subtract(position, camera.position), forward);
            for (int32_t axis = 0; axis < 3; ++axis)
            {
                const float denominator = Dot(direction, axes[axis]);
                if (std::abs(denominator) < FLT_EPSILON)
                {
                    continue;
                }
                const float t = Dot(Subtract(position, origin), axes[axis]) / denominator;
                const Float3 hit = Add(origin, Scale(direction, t));
                // 輪の手前の半分だけ（ImGuizmo と同じ）。
                if (std::abs(center_depth) - std::abs(Dot(Subtract(hit, camera.position), forward)) < -FLT_EPSILON)
                {
                    continue;
                }
                const Float3 offset = Normalize(Subtract(hit, position), {}, NORMALIZE_EPSILON);
                Float2 ideal;
                if (ToScreen(view_projection, width, height,
                             Add(position, Scale(offset, factor * ROTATION_RING_FACTOR)), ideal) &&
                    std::hypot(ideal.x - x, ideal.y - y) < RING_HIT_PIXELS)
                {
                    return true;
                }
            }
            return false;
        }

        // 移動と拡大縮小。中心の四角、軸。
        if (std::abs(x - center.x) <= CENTER_SQUARE_HALF_PIXELS && std::abs(y - center.y) <= CENTER_SQUARE_HALF_PIXELS)
        {
            return true;
        }
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            Float2 from;
            Float2 to;
            if (ToScreen(view_projection, width, height, Add(position, Scale(axes[axis], factor * AXIS_HIT_START)),
                         from) &&
                ToScreen(view_projection, width, height, Add(position, Scale(axes[axis], factor)), to) &&
                DistanceToSegment(mouse, from, to) < GizmoController::HANDLE_RADIUS_PIXELS)
            {
                return true;
            }
        }
        if (tool != GizmoTool::Move)
        {
            return false;
        }
        // 移動の平面（軸 i に直角な平面の、四角）。
        float ray_origin[3];
        float ray_direction[3];
        const Matrix4x4 view = camera.GetViewMatrix();
        const Matrix4x4 projection = camera.GetProjectionMatrix(aspect);
        ImGuizmo::ComputeMouseRay(&view.m[0][0], &projection.m[0][0], ImVec2(x, y), ImVec2(0.0f, 0.0f),
                                  ImVec2(static_cast<float>(width), static_cast<float>(height)), ray_origin,
                                  ray_direction);
        const Float3 origin = {ray_origin[0], ray_origin[1], ray_origin[2]};
        const Float3 direction = {ray_direction[0], ray_direction[1], ray_direction[2]};
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            const float denominator = Dot(direction, axes[axis]);
            if (std::abs(denominator) < FLT_EPSILON)
            {
                continue;
            }
            const float t = Dot(Subtract(position, origin), axes[axis]) / denominator;
            const Float3 offset = Scale(Subtract(Add(origin, Scale(direction, t)), position), 1.0f / factor);
            const float dx = Dot(axes[(axis + 1) % 3], offset);
            const float dy = Dot(axes[(axis + 2) % 3], offset);
            if (dx >= PLANE_QUAD_MIN && dx <= PLANE_QUAD_MAX && dy >= PLANE_QUAD_MIN && dy <= PLANE_QUAD_MAX)
            {
                return true;
            }
        }
        return false;
    }
}

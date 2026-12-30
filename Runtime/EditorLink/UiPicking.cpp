#include "pch.h"

#include "EditorLink/UiPicking.h"

#include <algorithm>
#include <cmath>

#include "RenderPipeline/Camera.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiRay.h"
#include "Scene/UI/UiWorldCanvas.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // 光線の z（視点の空間で 1 の長さ）がこれ以下なら、板と平行とみなす。
        constexpr float PARALLEL_EPSILON = 1e-6f;
        // world の XY の 2×2 の行列式がこれ以下なら、板の上でつぶれているとみなす。逆行列を求める Scene の関数より
        // 広く捨てる（Scene View では、板に垂直な要素を選ばせないため）。
        // 90 度の回転を float で作ると、0 にならずに 1e-7 ほど残るため、0 との比べにはしない。
        constexpr float DETERMINANT_EPSILON = 1e-6f;
        // World Space の要素の、X の軸と Y の軸の外積の長さがこれ以下なら、3D でつぶれているとみなす。
        // 面との交点を求める Scene の関数と同じ境目。
        constexpr float FLAT_AREA_EPSILON = 1e-12f;

        // 要素の局所座標からワールドへ。
        [[nodiscard]] DirectX::XMMATRIX LocalToWorldMatrix(const Scene::UiLayoutResult& layout,
                                                           const DirectX::XMFLOAT4X4& canvas_to_world)
        {
            return DirectX::XMMatrixMultiply(DirectX::XMLoadFloat4x4(&layout.world),
                                             DirectX::XMLoadFloat4x4(&canvas_to_world));
        }
    }

    ViewRay ComputeViewRay(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height, float x, float y)
    {
        const float view_width = static_cast<float>(std::max(width, 1u));
        const float view_height = static_cast<float>(std::max(height, 1u));
        const float tan_half = std::tan(camera.fov_y * 0.5f);
        const Float3 view_direction{(2.0f * x / view_width - 1.0f) * tan_half * (view_width / view_height),
                                    (1.0f - 2.0f * y / view_height) * tan_half, 1.0f};
        return {camera.position, TransformPoint(view_direction, MakeRotation(camera.rotation))};
    }

    std::optional<Float2> IntersectCanvasPlane(const ViewRay& ray)
    {
        if (std::abs(ray.direction.z) <= PARALLEL_EPSILON)
        {
            return std::nullopt;
        }
        const float distance = -ray.origin.z / ray.direction.z;
        if (!(distance > 0.0f))
        {
            return std::nullopt;
        }
        return Float2{ray.origin.x + ray.direction.x * distance, ray.origin.y + ray.direction.y * distance};
    }

    std::optional<Float2> CanvasToLocal(const Scene::UiLayoutResult& result, const Float2& canvas_point)
    {
        const DirectX::XMFLOAT4X4& world = result.world;
        const float determinant = world._11 * world._22 - world._12 * world._21;
        if (!(std::abs(determinant) > DETERMINANT_EPSILON) || !(result.scale_factor > 0.0f) ||
            !std::isfinite(result.scale_factor))
        {
            return std::nullopt;
        }
        // ここの点は px なので、UI の単位に直してから渡す。
        const std::optional<Vector2> local = Scene::CanvasToLocal(
            result, Vector2{canvas_point.x / result.scale_factor, canvas_point.y / result.scale_factor});
        return local ? std::optional<Float2>(Float2{local->x, local->y}) : std::nullopt;
    }

    Float2 LocalToCanvas(const Scene::UiLayoutResult& result, const Float2& local_point)
    {
        const DirectX::XMFLOAT4X4& world = result.world;
        return {(local_point.x * world._11 + local_point.y * world._21 + world._41) * result.scale_factor,
                (local_point.x * world._12 + local_point.y * world._22 + world._42) * result.scale_factor};
    }

    CanvasToWorld FindCanvasToWorld(Scene::Scene& scene, const Scene::UiLayoutResult& layout)
    {
        const auto root = scene.FindEntity(layout.canvas);
        if (!root || !root->Has<Scene::UiWorldCanvas>())
        {
            return std::nullopt;
        }
        return root->Read<Scene::UiWorldCanvas>().canvas_to_world;
    }

    std::optional<Float2> ScreenToUiLocal(const Scene::UiLayoutResult& layout, const CanvasToWorld& canvas_to_world,
                                          const RenderPipeline::Camera& camera, uint32_t width, uint32_t height,
                                          float x, float y)
    {
        const ViewRay ray = ComputeViewRay(camera, width, height, x, y);
        if (!canvas_to_world)
        {
            const std::optional<Float2> canvas_point = IntersectCanvasPlane(ray);
            return canvas_point ? CanvasToLocal(layout, *canvas_point) : std::nullopt;
        }
        const std::optional<Scene::UiPlaneHit> hit =
            Scene::IntersectUiPlane(layout, *canvas_to_world,
                                    Scene::UiRay{.origin = {ray.origin.x, ray.origin.y, ray.origin.z},
                                                 .direction = {ray.direction.x, ray.direction.y, ray.direction.z},
                                                 .near_depth = camera.near_plane,
                                                 .far_depth = camera.far_plane});
        return hit ? std::optional<Float2>(Float2{hit->local.x, hit->local.y}) : std::nullopt;
    }

    Float3 UiLocalToWorld(const Scene::UiLayoutResult& layout, const CanvasToWorld& canvas_to_world,
                          const Float2& local)
    {
        if (!canvas_to_world)
        {
            const Float2 point = LocalToCanvas(layout, local);
            return {point.x, point.y, 0.0f};
        }
        DirectX::XMFLOAT3 world;
        DirectX::XMStoreFloat3(&world,
                               DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(local.x, local.y, 0.0f, 1.0f),
                                                                LocalToWorldMatrix(layout, *canvas_to_world)));
        return {world.x, world.y, world.z};
    }

    bool IsUiFlat(const Scene::UiLayoutResult& layout, const CanvasToWorld& canvas_to_world)
    {
        if (!canvas_to_world)
        {
            return !CanvasToLocal(layout, EditorLink::LocalToCanvas(layout, Float2{0.0f, 0.0f}));
        }
        const DirectX::XMMATRIX matrix = LocalToWorldMatrix(layout, *canvas_to_world);
        const float area =
            DirectX::XMVectorGetX(DirectX::XMVector3Length(DirectX::XMVector3Cross(matrix.r[0], matrix.r[1])));
        return !(area > FLAT_AREA_EPSILON);
    }

    std::optional<Guid> PickUi(Scene::Scene& scene, const RenderPipeline::Camera& camera, uint32_t width,
                               uint32_t height, float x, float y)
    {
        const std::optional<Float2> canvas_point = IntersectCanvasPlane(ComputeViewRay(camera, width, height, x, y));
        if (!canvas_point)
        {
            return std::nullopt;
        }

        std::optional<Guid> picked;
        uint32_t picked_order = 0;
        scene.ForEach<Scene::UiLayoutResult>([&](Scene::Entity entity) {
            const Scene::UiLayoutResult& layout = entity.Read<Scene::UiLayoutResult>();
            const Scene::UiRect& rect = layout.rect;
            if (!layout.visible || !(rect.size.x > 0.0f) || !(rect.size.y > 0.0f) || !Scene::IsUiGraphicShown(entity))
            {
                return;
            }
            if (picked && layout.draw_order < picked_order)
            {
                return;
            }
            const std::optional<Float2> local = CanvasToLocal(layout, *canvas_point);
            if (!local || local->x < rect.min.x || local->y < rect.min.y || local->x > rect.min.x + rect.size.x ||
                local->y > rect.min.y + rect.size.y)
            {
                return;
            }
            // World Space の要素は、板の上には無い。板の上の UI として選ぶと、見えない位置で選ばれる。
            if (Scene::IsWorldSpaceUi(scene, layout))
            {
                return;
            }
            // 切り取られて見えない所は選ばない。回転した枠の外に見えている所は選ぶ（押す判定とは違う）。
            // ここの点は px なので、UI の単位に直す。倍率の検査は、上の CanvasToLocal が済ませている。
            if (!Scene::IsInsideClip(
                    layout, Vector2{canvas_point->x / layout.scale_factor, canvas_point->y / layout.scale_factor}))
            {
                return;
            }
            picked = entity.GetGuid();
            picked_order = layout.draw_order;
        });
        return picked;
    }
}

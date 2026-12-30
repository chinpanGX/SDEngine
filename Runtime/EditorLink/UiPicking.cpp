#include "pch.h"

#include "EditorLink/UiPicking.h"

#include <algorithm>
#include <cmath>

#include "RenderPipeline/Camera.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiGraphicTint.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiLayoutResult.h"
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

        [[nodiscard]] bool IsDrawn(const Scene::Entity& entity)
        {
            // 停止中のエディタでも、Toggle の印などは隠れる。
            // 隠れた要素が、奥の見える要素の選択をさえぎらないようにする。
            if (entity.Has<Scene::UiGraphicTint>() && entity.Read<Scene::UiGraphicTint>().is_hidden)
            {
                return false;
            }
            return (entity.Has<Scene::Image>() && entity.Read<Scene::Image>().enabled) ||
                   (entity.Has<Scene::Text>() && entity.Read<Scene::Text>().enabled);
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
            if (!layout.visible || !(rect.size.x > 0.0f) || !(rect.size.y > 0.0f) || !IsDrawn(entity))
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

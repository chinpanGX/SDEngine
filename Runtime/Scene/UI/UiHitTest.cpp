#include "pch.h"
#include "Scene/UI/UiHitTest.h"

#include <cmath>

#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/TransformMath.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectMask2D.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiGraphicTint.h"
#include "Scene/UI/UiRay.h"
#include "Scene/UI/UiWorldCanvas.h"

namespace SDEngine::Scene
{
    namespace
    {
        // world の XY の 2×2 の行列式の絶対値がこれ以下なら、つぶれているとみなす（逆行列で割れない）。
        constexpr float DETERMINANT_EPSILON = 1e-12f;

        // 四角の全体で判定する。色のアルファと中身（字、塗り）は見ない。
        [[nodiscard]] bool IsRaycastTarget(const Entity& entity)
        {
            // 描かれない要素は、奥の UI をさえぎらない。
            if (entity.Has<UiGraphicTint>() && entity.Read<UiGraphicTint>().is_hidden)
            {
                return false;
            }
            if (entity.Has<Image>())
            {
                const Image& image = entity.Read<Image>();
                if (image.enabled && image.raycast_target)
                {
                    return true;
                }
            }
            if (entity.Has<Text>())
            {
                const Text& text = entity.Read<Text>();
                return text.enabled && text.raycast_target;
            }
            return false;
        }

        // layout の属する根の Canvas が World Space なら、その Canvas。
        [[nodiscard]] std::optional<Entity> FindWorldCanvas(Scene& scene, const UiLayoutResult& layout)
        {
            const std::optional<Entity> canvas = scene.FindEntity(layout.canvas);
            return canvas && canvas->Has<UiWorldCanvas>() ? canvas : std::nullopt;
        }

        // 画面の UI だけの換算。
        [[nodiscard]] std::optional<Vector2> OverlayScreenToLocal(const UiLayoutResult& layout, Vector2 screen_point,
                                                                  UiScreenSize screen) noexcept
        {
            if (!std::isfinite(layout.scale_factor) || !(layout.scale_factor > 0.0f))
            {
                return std::nullopt;
            }
            return CanvasToLocal(layout, ScreenToCanvas(screen_point, screen, layout.scale_factor));
        }

        // World Space の UI の手前の順。描く順と同じ鍵で比べる。交点の奥行きで比べると、傾いた Canvas で、
        // 見えている方と押せる方が違ってしまう。
        struct WorldOrder
        {
            int32_t sorting_order = 0;
            // カメラから、Canvas の中心まで。
            float distance = 0.0f;
            uint32_t draw_order = 0;

            [[nodiscard]] bool IsInFrontOf(const WorldOrder& other) const noexcept
            {
                if (this->sorting_order != other.sorting_order)
                {
                    return this->sorting_order > other.sorting_order;
                }
                if (this->distance != other.distance)
                {
                    return this->distance < other.distance;
                }
                return this->draw_order > other.draw_order;
            }
        };

        [[nodiscard]] Guid FindTopWorldTarget(Scene& scene, Vector2 screen_point)
        {
            bool has_world_canvas = false;
            scene.ForEach<UiWorldCanvas>([&has_world_canvas](Entity) { has_world_canvas = true; });
            const std::optional<UiRay> ray = has_world_canvas ? ScreenToRay(scene, screen_point) : std::nullopt;
            if (!ray)
            {
                return {};
            }
            Guid top;
            std::optional<WorldOrder> top_order;
            scene.ForEach<UiLayoutResult>([&](Entity entity) {
                const UiLayoutResult& layout = entity.Read<UiLayoutResult>();
                if (!layout.visible || !IsRaycastTarget(entity))
                {
                    return;
                }
                const std::optional<Entity> canvas = FindWorldCanvas(scene, layout);
                if (!canvas)
                {
                    return;
                }
                const UiWorldCanvas& world_canvas = canvas->Read<UiWorldCanvas>();
                const std::optional<UiPlaneHit> hit = IntersectUiPlane(layout, world_canvas.canvas_to_world, *ray);
                if (!hit || !hit->is_front || !Contains(layout.rect, hit->local))
                {
                    return;
                }
                const Vector3& center = world_canvas.center;
                const WorldOrder order{
                    .sorting_order = canvas->Has<Canvas>() ? canvas->Read<Canvas>().sorting_order : 0,
                    .distance = Length({center.x - ray->origin.x, center.y - ray->origin.y, center.z - ray->origin.z}),
                    .draw_order = layout.draw_order};
                if (top_order && !order.IsInFrontOf(*top_order))
                {
                    return;
                }
                const Vector2 canvas_point = LocalToCanvas(layout, hit->local);
                if (!IsInsideClip(layout, canvas_point) || !IsInsideRectMasks(scene, entity, canvas_point))
                {
                    return;
                }
                top = entity.GetGuid();
                top_order = order;
            });
            return top;
        }
    }

    bool IsUiGraphicShown(const Entity& entity)
    {
        if (entity.Has<UiGraphicTint>() && entity.Read<UiGraphicTint>().is_hidden)
        {
            return false;
        }
        return (entity.Has<Image>() && entity.Read<Image>().enabled) ||
               (entity.Has<Text>() && entity.Read<Text>().enabled);
    }

    Vector2 InputToScreen(Float2 mouse, const UiInputRect& rect, UiScreenSize screen) noexcept
    {
        if (!(rect.width > 0.0f) || !(rect.height > 0.0f))
        {
            return {mouse.x, mouse.y};
        }
        return {(mouse.x - rect.x) * static_cast<float>(screen.width) / rect.width,
                (mouse.y - rect.y) * static_cast<float>(screen.height) / rect.height};
    }

    Vector2 ScreenToCanvas(Vector2 screen_point, UiScreenSize screen, float scale_factor) noexcept
    {
        return {screen_point.x / scale_factor, (static_cast<float>(screen.height) - screen_point.y) / scale_factor};
    }

    std::optional<Vector2> CanvasToLocal(const UiLayoutResult& layout, Vector2 canvas_point) noexcept
    {
        // Z は捨てる（描画と同じ平行投影にするため）。
        const DirectX::XMFLOAT4X4& world = layout.world;
        const float determinant = world._11 * world._22 - world._12 * world._21;
        if (!std::isfinite(determinant) || !(std::abs(determinant) > DETERMINANT_EPSILON))
        {
            return std::nullopt;
        }
        const float x = canvas_point.x - world._41;
        const float y = canvas_point.y - world._42;
        return Vector2{(x * world._22 - y * world._21) / determinant, (y * world._11 - x * world._12) / determinant};
    }

    Vector2 LocalToCanvas(const UiLayoutResult& layout, Vector2 local) noexcept
    {
        const DirectX::XMFLOAT4X4& world = layout.world;
        return {local.x * world._11 + local.y * world._21 + world._41,
                local.x * world._12 + local.y * world._22 + world._42};
    }

    Vector2 CanvasToScreen(Vector2 canvas_point, UiScreenSize screen, float scale_factor) noexcept
    {
        return {canvas_point.x * scale_factor, static_cast<float>(screen.height) - canvas_point.y * scale_factor};
    }

    Float2 ScreenToInput(Vector2 screen_point, const UiInputRect& rect, UiScreenSize screen) noexcept
    {
        if (!(rect.width > 0.0f) || !(rect.height > 0.0f))
        {
            return {screen_point.x, screen_point.y};
        }
        return {screen_point.x * rect.width / static_cast<float>(screen.width) + rect.x,
                screen_point.y * rect.height / static_cast<float>(screen.height) + rect.y};
    }

    std::optional<Vector2> ScreenToLocal(Scene& scene, const UiLayoutResult& layout, Vector2 screen_point)
    {
        const std::optional<Entity> canvas = FindWorldCanvas(scene, layout);
        if (!canvas)
        {
            return OverlayScreenToLocal(layout, screen_point, scene.GetUiScreenSize());
        }
        const std::optional<UiRay> ray = ScreenToRay(scene, screen_point);
        const std::optional<UiPlaneHit> hit =
            ray ? IntersectUiPlane(layout, canvas->Read<UiWorldCanvas>().canvas_to_world, *ray) : std::nullopt;
        return hit ? std::optional(hit->local) : std::nullopt;
    }

    std::optional<Vector2> LocalToScreen(Scene& scene, const UiLayoutResult& layout, Vector2 local)
    {
        const std::optional<Entity> canvas = FindWorldCanvas(scene, layout);
        if (!canvas)
        {
            return CanvasToScreen(LocalToCanvas(layout, local), scene.GetUiScreenSize(), layout.scale_factor);
        }
        const DirectX::XMFLOAT4X4 matrix =
            MultiplyMatrices(layout.world, canvas->Read<UiWorldCanvas>().canvas_to_world);
        return WorldToScreen(scene, {local.x * matrix._11 + local.y * matrix._21 + matrix._41,
                                     local.x * matrix._12 + local.y * matrix._22 + matrix._42,
                                     local.x * matrix._13 + local.y * matrix._23 + matrix._43});
    }

    bool Contains(const UiRect& rect, Vector2 local) noexcept
    {
        if (!(rect.size.x > 0.0f) || !(rect.size.y > 0.0f))
        {
            return false;
        }
        return local.x >= rect.min.x && local.x < rect.min.x + rect.size.x && local.y > rect.min.y &&
               local.y <= rect.min.y + rect.size.y;
    }

    bool IsInsideClip(const UiLayoutResult& layout, Vector2 canvas_point) noexcept
    {
        return !layout.has_clip || Contains(layout.clip, canvas_point);
    }

    bool IsInsideRectMasks(Scene& scene, Entity entity, Vector2 canvas_point)
    {
        // 枠の一覧は作らない（毎フレーム呼ぶので、ヒープを確保しないため）。親をたどりながら比べる。
        Entity current = entity;
        while (current.Has<Parent>())
        {
            const std::optional<Entity> parent = scene.FindEntity(current.Read<Parent>().parent);
            if (!parent)
            {
                break;
            }
            current = *parent;
            // 無効な枠と、Rect Transform の無い枠は、切り取らないので比べない。
            if (!current.Has<RectMask2D>() || !current.Read<RectMask2D>().enabled || !current.Has<UiLayoutResult>())
            {
                continue;
            }
            const UiLayoutResult& layout = current.Read<UiLayoutResult>();
            const std::optional<Vector2> local = CanvasToLocal(layout, canvas_point);
            if (!local || !Contains(layout.rect, *local))
            {
                return false;
            }
        }
        return true;
    }

    Guid FindTopRaycastTarget(Scene& scene, Vector2 screen_point)
    {
        const UiScreenSize screen = scene.GetUiScreenSize();
        // 絵の外（余白）は、端に寄せずに当たり無しにする。
        if (!(screen_point.x >= 0.0f && screen_point.x < static_cast<float>(screen.width) && screen_point.y >= 0.0f &&
              screen_point.y < static_cast<float>(screen.height)))
        {
            return {};
        }
        Guid top;
        bool found = false;
        uint32_t top_order = 0;
        scene.ForEach<UiLayoutResult>([&](Entity entity) {
            const UiLayoutResult& layout = entity.Read<UiLayoutResult>();
            if (!layout.visible || (found && layout.draw_order <= top_order))
            {
                return;
            }
            if (!(layout.scale_factor > 0.0f) || !std::isfinite(layout.scale_factor) || !IsRaycastTarget(entity))
            {
                return;
            }
            const Vector2 canvas_point = ScreenToCanvas(screen_point, screen, layout.scale_factor);
            const std::optional<Vector2> local = CanvasToLocal(layout, canvas_point);
            if (!local || !Contains(layout.rect, *local))
            {
                return;
            }
            // World Space の要素の world は、画面の点への行列ではない。画面の UI として当てると、
            // 見えない位置で当たる。根の Canvas を引くので、四角の中と分かったあとで調べる。
            if (IsWorldSpaceUi(scene, layout))
            {
                return;
            }
            // 切り取られた所は、奥の UI をさえぎらない。
            if (!IsInsideClip(layout, canvas_point) || !IsInsideRectMasks(scene, entity, canvas_point))
            {
                return;
            }
            top = entity.GetGuid();
            top_order = layout.draw_order;
            found = true;
        });
        return found ? top : FindTopWorldTarget(scene, screen_point);
    }
}

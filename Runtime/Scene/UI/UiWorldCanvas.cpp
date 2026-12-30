#include "pch.h"
#include "Scene/UI/UiWorldCanvas.h"

#include "Scene/ComponentRegistration.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    // 保存と digest の対象外。
    SDENGINE_RUNTIME_ONLY_COMPONENT(UiWorldCanvas, ClassId::Script)

    Vector3 UiLocalToWorld(const UiLayoutResult& layout, const DirectX::XMFLOAT4X4& canvas_to_world,
                           Vector2 local) noexcept
    {
        const DirectX::XMFLOAT4X4 matrix = MultiplyMatrices(layout.world, canvas_to_world);
        return {local.x * matrix._11 + local.y * matrix._21 + matrix._41,
                local.x * matrix._12 + local.y * matrix._22 + matrix._42,
                local.x * matrix._13 + local.y * matrix._23 + matrix._43};
    }

    std::array<Vector3, 4> ComputeUiWorldCorners(const UiLayoutResult& layout,
                                                 const DirectX::XMFLOAT4X4& canvas_to_world) noexcept
    {
        const Vector2 min = layout.rect.min;
        const Vector2 max{min.x + layout.rect.size.x, min.y + layout.rect.size.y};
        return {UiLocalToWorld(layout, canvas_to_world, min), UiLocalToWorld(layout, canvas_to_world, {min.x, max.y}),
                UiLocalToWorld(layout, canvas_to_world, max), UiLocalToWorld(layout, canvas_to_world, {max.x, min.y})};
    }

    std::optional<Entity> FindWorldCanvas(Scene& scene, const UiLayoutResult& layout)
    {
        const std::optional<Entity> canvas = scene.FindEntity(layout.canvas);
        return canvas && canvas->Has<UiWorldCanvas>() ? canvas : std::nullopt;
    }

    bool IsWorldSpaceUi(Scene& scene, const UiLayoutResult& layout)
    {
        return FindWorldCanvas(scene, layout).has_value();
    }
}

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

    std::array<Vector3, 4> ComputeUiWorldCorners(const UiLayoutResult& layout,
                                                 const DirectX::XMFLOAT4X4& canvas_to_world) noexcept
    {
        const DirectX::XMFLOAT4X4 matrix = MultiplyMatrices(layout.world, canvas_to_world);
        const auto move = [&matrix](float x, float y) {
            return Vector3{x * matrix._11 + y * matrix._21 + matrix._41, x * matrix._12 + y * matrix._22 + matrix._42,
                           x * matrix._13 + y * matrix._23 + matrix._43};
        };
        const Vector2 min = layout.rect.min;
        const Vector2 max{min.x + layout.rect.size.x, min.y + layout.rect.size.y};
        return {move(min.x, min.y), move(min.x, max.y), move(max.x, max.y), move(max.x, min.y)};
    }

    bool IsWorldSpaceUi(Scene& scene, const UiLayoutResult& layout)
    {
        const std::optional<Entity> canvas = scene.FindEntity(layout.canvas);
        return canvas && canvas->Has<UiWorldCanvas>();
    }
}

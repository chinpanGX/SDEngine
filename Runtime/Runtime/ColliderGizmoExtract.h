#pragma once

#include <span>
#include <vector>

#include "Core/Guid.h"
#include "Physics/PhysicsShape.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine
{
    // 物理の形を、線の形に移す。rotation は、長さ 1 にして入れる（全部が 0 なら、回転なし）。
    [[nodiscard]] RenderPipeline::ColliderGizmoInput ToColliderGizmoInput(const Physics::ShapeDesc& shape);

    // selection のエンティティが持つ Collider の形を、ワールドの値で集める。out は空にしてから足す。
    // 集めるのは、エンティティが親を含めてアクティブで、Collider が有効なものだけ。子はたどらない。
    // 形は、物理と同じ MakeShapeDesc で作る。MakeShapeDesc が断った Collider は、物理も使わないので集めない。
    // out の容量は残すので、定常の状態ではヒープを確保しない。
    void ExtractColliderGizmos(Scene::Scene& scene, std::span<const Guid> selection,
                               std::vector<RenderPipeline::ColliderGizmoInput>& out);
}

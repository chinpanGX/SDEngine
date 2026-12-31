#include "Runtime/ColliderGizmoExtract.h"

#include <cmath>
#include <memory>
#include <optional>

#include <DirectXMath.h>

#include "Physics/MeshShape.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/ColliderShape.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/PhysicsHierarchy.h"
#include "Scene/Physics/SphereCollider.h"
#include "Scene/Scene.h"

namespace SDEngine
{
    namespace
    {
        template <typename Collider>
        void AppendCollider(Scene::Entity entity, const DirectX::XMFLOAT4X4& world,
                            std::vector<RenderPipeline::ColliderGizmoInput>& out)
        {
            if (!entity.Has<Collider>())
            {
                return;
            }
            const Collider& collider = entity.Read<Collider>();
            if (!collider.enabled)
            {
                return;
            }
            if (const auto shape = Scene::MakeShapeDesc(collider, world))
            {
                out.push_back(ToColliderGizmoInput(*shape));
            }
        }
    }

    RenderPipeline::ColliderGizmoInput ToColliderGizmoInput(const Physics::ShapeDesc& shape)
    {
        RenderPipeline::ColliderGizmoInput input;
        switch (shape.type)
        {
        case Physics::ShapeType::Box:
            input.shape = RenderPipeline::ColliderGizmoShape::Box;
            break;
        case Physics::ShapeType::Sphere:
            input.shape = RenderPipeline::ColliderGizmoShape::Sphere;
            break;
        case Physics::ShapeType::Capsule:
            input.shape = RenderPipeline::ColliderGizmoShape::Capsule;
            break;
        case Physics::ShapeType::Mesh:
            input.shape = RenderPipeline::ColliderGizmoShape::Mesh;
            if (shape.mesh)
            {
                // 形の中の並びを指す。形が生きているあいだ使える。
                input.line_points =
                    std::shared_ptr<const std::vector<Float3>>(shape.mesh, &shape.mesh->GetLinePoints());
            }
            break;
        }
        input.position = {shape.position.x, shape.position.y, shape.position.z};
        const Quaternion& rotation = shape.rotation;
        const float length = std::sqrt(rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z +
                                       rotation.w * rotation.w);
        if (length > 0.0f)
        {
            input.rotation = {rotation.x / length, rotation.y / length, rotation.z / length, rotation.w / length};
        }
        input.half_extents = {shape.half_extents.x, shape.half_extents.y, shape.half_extents.z};
        input.radius = shape.radius;
        input.half_height = shape.half_height;
        return input;
    }

    void ExtractColliderGizmos(Scene::Scene& scene, std::span<const Guid> selection,
                               std::vector<RenderPipeline::ColliderGizmoInput>& out)
    {
        out.clear();
        for (const Guid& guid : selection)
        {
            const std::optional<Scene::Entity> entity = scene.FindEntity(guid);
            // 親が非アクティブなら、物理も子の Collider を使わない。
            if (!entity || !Scene::IsActiveInHierarchy(scene, *entity))
            {
                continue;
            }
            const DirectX::XMFLOAT4X4 world = entity->Has<Scene::LocalToWorld>()
                                                  ? entity->Read<Scene::LocalToWorld>().matrix
                                                  : Scene::LocalToWorld{}.matrix;
            AppendCollider<Scene::BoxCollider>(*entity, world, out);
            AppendCollider<Scene::SphereCollider>(*entity, world, out);
            AppendCollider<Scene::CapsuleCollider>(*entity, world, out);
            if (entity->Has<Scene::MeshCollider>())
            {
                const Scene::MeshCollider& collider = entity->Read<Scene::MeshCollider>();
                // 線は、物理が使う形と同じにする。物理が断る組は描かない。
                if (collider.enabled &&
                    Scene::GetMeshColliderProblem(collider, Scene::FindOwnerRigidbody(scene, *entity)) ==
                        Scene::MeshColliderProblem::None)
                {
                    if (const auto shape = Scene::MakeShapeDesc(collider, world))
                    {
                        out.push_back(ToColliderGizmoInput(*shape));
                    }
                }
            }
        }
    }
}

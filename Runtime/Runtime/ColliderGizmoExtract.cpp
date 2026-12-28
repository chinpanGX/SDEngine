#include "Runtime/ColliderGizmoExtract.h"

#include <cmath>
#include <optional>

#include <DirectXMath.h>

#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/ColliderShape.h"
#include "Scene/Physics/SphereCollider.h"
#include "Scene/Scene.h"

namespace SDEngine
{
    namespace
    {
        // 自分と、親のどれもがアクティブか。親が非アクティブなら、物理も子の Collider を使わない。
        bool IsActiveInHierarchy(Scene::Scene& scene, Scene::Entity entity)
        {
            std::optional<Scene::Entity> current = entity;
            while (current)
            {
                if (current->Has<Scene::EntityInfo>() && !current->Read<Scene::EntityInfo>().is_active)
                {
                    return false;
                }
                if (!current->Has<Scene::Parent>())
                {
                    break;
                }
                current = scene.FindEntity(current->Read<Scene::Parent>().parent);
            }
            return true;
        }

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
            if (!entity || !IsActiveInHierarchy(scene, *entity))
            {
                continue;
            }
            const DirectX::XMFLOAT4X4 world = entity->Has<Scene::LocalToWorld>()
                                                  ? entity->Read<Scene::LocalToWorld>().matrix
                                                  : Scene::LocalToWorld{}.matrix;
            AppendCollider<Scene::BoxCollider>(*entity, world, out);
            AppendCollider<Scene::SphereCollider>(*entity, world, out);
            AppendCollider<Scene::CapsuleCollider>(*entity, world, out);
        }
    }
}

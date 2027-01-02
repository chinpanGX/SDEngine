#include "pch.h"
#include "Scene/Physics/MeshShapeRequests.h"

#include "Scene/Physics/ColliderShape.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/PhysicsHierarchy.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Scene.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    std::vector<MeshShapeRequest> CollectMeshShapeRequests(Scene& scene)
    {
        std::vector<MeshShapeRequest> requests;
        if (!scene.HasAny<MeshCollider>())
        {
            return requests;
        }
        PhysicsHierarchy hierarchy;
        hierarchy.Build(scene);
        const std::span<PhysicsNode> nodes = hierarchy.GetNodes();
        for (const PhysicsNode& node : nodes)
        {
            if (!node.is_active || !node.is_finite || !node.entity.Has<MeshCollider>())
            {
                continue;
            }
            const MeshCollider& collider = node.entity.Read<MeshCollider>();
            const PhysicsNode& body = node.owner >= 0 ? nodes[static_cast<size_t>(node.owner)] : node;
            const Rigidbody* const owner = node.owner >= 0 ? &body.entity.Read<Rigidbody>() : nullptr;
            if (!collider.enabled || collider.mesh == AssetRef{} ||
                GetMeshColliderProblem(collider, owner) != MeshColliderProblem::None)
            {
                continue;
            }
            if (const auto scale = FindMeshScale(MultiplyMatrices(node.chain, MakeBodyScale(body))))
            {
                requests.push_back({.mesh = collider.mesh, .is_convex = collider.convex, .scale = *scale});
            }
        }
        return requests;
    }
}

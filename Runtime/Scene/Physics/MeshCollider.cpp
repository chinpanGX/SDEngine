#include "pch.h"
#include "Scene/Physics/MeshCollider.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/Physics/Rigidbody.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(MeshCollider, "Physics", ClassId::MeshCollider, SDENGINE_FIELD(enabled), SDENGINE_FIELD(convex),
                       SDENGINE_FIELD(is_trigger), SDENGINE_FIELD(material, .asset_type = "PhysicsMaterial"),
                       SDENGINE_FIELD(mesh, .asset_type = "Mesh"))

    MeshColliderProblem GetMeshColliderProblem(const MeshCollider& collider, const Rigidbody* owner)
    {
        if (collider.convex)
        {
            return MeshColliderProblem::None;
        }
        if (collider.is_trigger)
        {
            return MeshColliderProblem::TriangleTrigger;
        }
        if (owner != nullptr && !owner->is_kinematic)
        {
            return MeshColliderProblem::TriangleOnDynamic;
        }
        return MeshColliderProblem::None;
    }
}

#include "pch.h"
#include "Scene/Animation/AnimatorBones.h"

#include <optional>

#include "Scene/Hierarchy.h"

namespace SDEngine::Scene
{
    void CollectAnimatorBones(Scene& scene, Entity root, std::vector<AnimatorBone>& out)
    {
        if (!root.Has<Children>())
        {
            return;
        }
        for (const Guid& child : root.Read<Children>().children)
        {
            const std::optional<Entity> entity = scene.FindEntity(child);
            if (!entity)
            {
                continue;
            }
            if (entity->Has<VrmNodeReference>())
            {
                out.push_back({child, entity->Read<VrmNodeReference>()});
            }
            CollectAnimatorBones(scene, *entity, out);
        }
    }
}

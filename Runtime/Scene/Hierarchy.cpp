#include "pch.h"
#include "Scene/Hierarchy.h"

#include <optional>

#include "Scene/ComponentRegistration.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    // 親子と並び順は、型情報（schema.json）には出さず、命令と全体送りで運ぶ。
    SDENGINE_RUNTIME_ONLY_COMPONENT(Parent, ClassId::Script)
    SDENGINE_RUNTIME_ONLY_COMPONENT(Children, ClassId::Script)

    bool IsActiveInHierarchy(Scene& scene, Entity entity)
    {
        Entity current = entity;
        while (true)
        {
            if (current.Has<EntityInfo>() && !current.Read<EntityInfo>().is_active)
            {
                return false;
            }
            if (!current.Has<Parent>())
            {
                return true;
            }
            const std::optional<Entity> parent = scene.FindEntity(current.Read<Parent>().parent);
            if (!parent.has_value())
            {
                return true;
            }
            current = *parent;
        }
    }
}

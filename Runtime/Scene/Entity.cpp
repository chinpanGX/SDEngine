#include "pch.h"
#include "Scene/Entity.h"

#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    bool Entity::IsValid() const
    {
        const entt::registry& registry = this->GetRegistry();
        return registry.valid(this->handle) && registry.all_of<EntityGuid>(this->handle);
    }

    Guid Entity::GetGuid() const
    {
        Check(this->IsValid(), "無効な Entity の GUID を読んだ");
        return this->GetRegistry().get<EntityGuid>(this->handle).guid;
    }

    entt::registry& Entity::GetRegistry() const
    {
        return this->scene->registry;
    }
}

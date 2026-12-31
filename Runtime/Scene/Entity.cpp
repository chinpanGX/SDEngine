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

    uint32_t Entity::GetPickId() const
    {
        Check(this->IsValid(), "無効な Entity の ID バッファの番号を読んだ");
        return static_cast<uint32_t>(entt::to_integral(this->handle)) + 1u;
    }

    uint64_t Entity::GetRevision() const
    {
        Check(this->IsValid(), "無効な Entity の世代番号を読んだ");
        return std::as_const(this->GetRegistry()).get<EntityRevision>(this->handle).value;
    }

    void Entity::BumpRevision() const
    {
        this->GetRegistry().get<EntityRevision>(this->handle).value = this->scene->next_revision++;
    }

    void Entity::BumpPhysicsRevision() const
    {
        ++this->scene->physics_revision;
    }

    entt::registry& Entity::GetRegistry() const
    {
        return this->scene->registry;
    }
}

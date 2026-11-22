#include "pch.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    Result<Entity, SceneError> Scene::CreateEntity(const Guid& guid)
    {
        if (this->entities.contains(guid))
        {
            return std::unexpected(SceneError::DuplicateGuid);
        }
        const entt::entity handle = this->registry.create();
        this->registry.emplace<EntityGuid>(handle, EntityGuid{guid});
        this->entities.emplace(guid, handle);
        return Entity(*this, handle);
    }

    void Scene::DestroyEntity(Entity entity)
    {
        Check(entity.scene == this, "別の Scene の Entity を削除した");
        Check(entity.IsValid(), "無効な Entity を削除した");
        this->entities.erase(entity.GetGuid());
        this->registry.destroy(entity.handle);
    }

    std::optional<Entity> Scene::FindEntity(const Guid& guid)
    {
        const auto found = this->entities.find(guid);
        if (found == this->entities.end())
        {
            return std::nullopt;
        }
        return Entity(*this, found->second);
    }

    uint32_t Scene::GetEntityCount() const noexcept
    {
        return static_cast<uint32_t>(this->entities.size());
    }
}

#include "pch.h"
#include "Scene/Particles/ParticleScene.h"

#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    size_t ParticleScene::FindIndex(entt::entity entity) const noexcept
    {
        const size_t count = this->instances.size();
        for (size_t offset = 0; offset < count; ++offset)
        {
            const size_t index = (this->next_index + offset) % count;
            if (this->instances[index].entity == entity)
            {
                return index;
            }
        }
        return count;
    }

    ParticleInstance* ParticleScene::Find(entt::entity entity) noexcept
    {
        const size_t index = this->FindIndex(entity);
        if (index == this->instances.size())
        {
            return nullptr;
        }
        this->next_index = index + 1;
        return &this->instances[index];
    }

    const ParticleInstance* ParticleScene::Find(entt::entity entity) const noexcept
    {
        const size_t index = this->FindIndex(entity);
        return index == this->instances.size() ? nullptr : &this->instances[index];
    }

    ParticleInstance& ParticleScene::GetOrCreate(entt::entity entity)
    {
        if (ParticleInstance* const found = this->Find(entity))
        {
            return *found;
        }
        ParticleInstance& created = this->instances.emplace_back();
        created.entity = entity;
        return created;
    }

    void ParticleScene::RemoveMissing(Scene& scene)
    {
        std::erase_if(this->instances, [&scene](const ParticleInstance& row) {
            const auto entity = scene.FindEntityByPickId(static_cast<uint32_t>(entt::to_integral(row.entity)) + 1u);
            return !entity.has_value() || !entity->Has<ParticleSystem>();
        });
        this->next_index = 0;
    }

    std::span<const ParticleInstance> ParticleScene::GetInstances() const noexcept
    {
        return this->instances;
    }
}

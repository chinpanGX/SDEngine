#include "pch.h"
#include "Scene/Particles/ParticleScene.h"

#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    uint32_t ParticleScene::FindIndex(entt::entity entity) const noexcept
    {
        const auto count = static_cast<uint32_t>(this->instances.size());
        const auto first = static_cast<uint32_t>(this->next_index);
        for (uint32_t offset = 0; offset < count; ++offset)
        {
            const uint32_t index = (first + offset) % count;
            if (this->instances[index].entity == entity)
            {
                return index;
            }
        }
        return count;
    }

    ParticleInstance* ParticleScene::Find(entt::entity entity) noexcept
    {
        const uint32_t index = this->FindIndex(entity);
        if (index == this->instances.size())
        {
            return nullptr;
        }
        this->next_index = index + 1;
        return &this->instances[index];
    }

    const ParticleInstance* ParticleScene::Find(entt::entity entity) const noexcept
    {
        const uint32_t index = this->FindIndex(entity);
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

    void ParticleScene::Remove(entt::entity entity)
    {
        const uint32_t index = this->FindIndex(entity);
        if (index == this->instances.size())
        {
            return;
        }
        this->instances.erase(this->instances.begin() + index);
        // 消した行の次の行が、同じ番号に詰まる。
        this->next_index = index;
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

    bool ParticleScene::RecordWarning(Entity entity, ParticleWarningReason reason)
    {
        const Warning warning{.entity = entity, .reason = reason};
        if (std::ranges::contains(this->warnings, warning))
        {
            return false;
        }
        this->warnings.push_back(warning);
        return true;
    }

    void ParticleScene::ForgetWarnings(Entity entity)
    {
        std::erase_if(this->warnings, [&entity](const Warning& warning) { return warning.entity == entity; });
    }

    std::vector<Guid>& ParticleScene::GetWalkStack() noexcept
    {
        return this->walk_stack;
    }
}

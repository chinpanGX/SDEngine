#include "pch.h"
#include "Scene/Particles/ParticleSubEmission.h"

#include <DirectXMath.h>

#include "Scene/Hierarchy.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] DirectX::XMMATRIX LoadMatrix(const Matrix4x4& matrix)
        {
            DirectX::XMFLOAT4X4 stored;
            std::memcpy(&stored, matrix.m, sizeof(stored));
            return DirectX::XMLoadFloat4x4(&stored);
        }
    }

    void ParticleSubEmitterLinks::Build(Scene& scene, std::span<const entt::entity> entities)
    {
        this->nodes.assign(entities.begin(), entities.end());
        std::ranges::sort(this->nodes);
        this->CollectLinks(scene);
        this->CollectRegistrations(scene);
        this->RemoveCycles();
        this->is_built = true;
    }

    void ParticleSubEmitterLinks::CollectLinks(Scene& scene)
    {
        this->links.clear();
        for (const entt::entity node : this->nodes)
        {
            const std::optional<Entity> parent =
                scene.FindEntityByPickId(static_cast<uint32_t>(entt::to_integral(node)) + 1u);
            if (!parent.has_value() || !parent->Has<ParticleSystem>())
            {
                continue;
            }
            const ParticleSystem& system = parent->Read<ParticleSystem>();
            if (!system.enabled || !system.sub_emitters_enabled || system.sub_emitters.empty() ||
                !IsActiveInHierarchy(scene, *parent))
            {
                continue;
            }
            for (uint32_t row = 0; row < system.sub_emitters.size(); ++row)
            {
                const std::optional<Entity> found = scene.FindEntity(system.sub_emitters[row].system.guid);
                if (!found.has_value() || !found->Has<ParticleSystem>())
                {
                    continue;
                }
                const auto target = static_cast<entt::entity>(found->GetPickId() - 1u);
                if (std::ranges::binary_search(this->nodes, target))
                {
                    this->links.push_back({.parent = node, .target = target, .row_index = row});
                }
            }
        }
    }

    void ParticleSubEmitterLinks::CollectRegistrations(Scene& scene)
    {
        this->registrations.clear();
        ParticleScene& particles = scene.GetOrCreateParticleScene();
        for (const Link& link : this->links)
        {
            const ParticleInstance* const parent = particles.Find(link.parent);
            this->registrations.push_back(
                {.entity = link.target,
                 .are_parents_paused = parent != nullptr && parent->play_state == ParticlePlayState::Paused});
        }
        std::ranges::sort(this->registrations, {}, &Registration::entity);
        size_t kept = 0;
        for (const Registration& item : this->registrations)
        {
            if (kept > 0 && this->registrations[kept - 1].entity == item.entity)
            {
                this->registrations[kept - 1].are_parents_paused =
                    this->registrations[kept - 1].are_parents_paused && item.are_parents_paused;
            }
            else
            {
                this->registrations[kept++] = item;
            }
        }
        this->registrations.resize(kept);
    }

    void ParticleSubEmitterLinks::RemoveCycles()
    {
        this->cycle_parents.clear();
        this->cycle_marks.clear();
        this->visits.assign(this->nodes.size(), 0);
        for (uint32_t index = 0; index < this->links.size(); ++index)
        {
            this->cycle_marks.push_back(this->IsCycle(this->links[index], index + 1) ? 1 : 0);
        }
        // 全部の行を調べてから外す。先に外すと、輪の残りの行が、輪に見えなくなる。
        size_t kept = 0;
        for (size_t index = 0; index < this->links.size(); ++index)
        {
            const Link link = this->links[index];
            if (this->cycle_marks[index] == 0)
            {
                this->links[kept++] = link;
            }
            else if (this->cycle_parents.empty() || this->cycle_parents.back() != link.parent)
            {
                this->cycle_parents.push_back(link.parent);
            }
        }
        this->links.resize(kept);
    }

    bool ParticleSubEmitterLinks::IsCycle(const Link& link, uint32_t visit)
    {
        this->walk_stack.clear();
        this->walk_stack.push_back(link.target);
        while (!this->walk_stack.empty())
        {
            const entt::entity current = this->walk_stack.back();
            this->walk_stack.pop_back();
            if (current == link.parent)
            {
                return true;
            }
            const auto node = static_cast<size_t>(std::ranges::lower_bound(this->nodes, current) - this->nodes.begin());
            if (this->visits[node] == visit)
            {
                continue;
            }
            this->visits[node] = visit;
            for (const Link& next : this->GetLinks(current))
            {
                this->walk_stack.push_back(next.target);
            }
        }
        return false;
    }

    void ParticleSubEmitterLinks::Clear()
    {
        this->links.clear();
        this->registrations.clear();
        this->cycle_parents.clear();
        this->is_built = false;
    }

    bool ParticleSubEmitterLinks::IsBuilt() const noexcept
    {
        return this->is_built;
    }

    const ParticleSubEmitterLinks::Registration* ParticleSubEmitterLinks::FindRegistration(
        entt::entity entity) const noexcept
    {
        const auto found = std::ranges::lower_bound(this->registrations, entity, {}, &Registration::entity);
        return found != this->registrations.end() && found->entity == entity ? &*found : nullptr;
    }

    bool ParticleSubEmitterLinks::IsRegistered(entt::entity entity) const noexcept
    {
        return this->FindRegistration(entity) != nullptr;
    }

    bool ParticleSubEmitterLinks::AreParentsPaused(entt::entity entity) const noexcept
    {
        const Registration* const found = this->FindRegistration(entity);
        return found != nullptr && found->are_parents_paused;
    }

    std::span<const ParticleSubEmitterLinks::Link> ParticleSubEmitterLinks::GetLinks(entt::entity parent) const noexcept
    {
        const auto range = std::ranges::equal_range(this->links, parent, {}, &Link::parent);
        return {range.begin(), range.end()};
    }

    std::span<const entt::entity> ParticleSubEmitterLinks::GetCycleParents() const noexcept
    {
        return this->cycle_parents;
    }

    Matrix4x4 ComputeSubEmitterRotation(const Vector3& velocity, const Matrix4x4& world, const Matrix4x4& local)
    {
        const float length = Length({velocity.x, velocity.y, velocity.z});
        if (!(length > 0.0f) || !std::isfinite(length))
        {
            return world;
        }
        using namespace DirectX;
        const XMMATRIX world_rotation = LoadMatrix(world);
        const XMVECTOR forward = XMVectorScale(XMVectorSet(velocity.x, velocity.y, velocity.z, 0.0f), 1.0f / length);
        // 部品から見て前へ進むときは部品の Y を、横へ進むときは部品の Z を、上の向きにする。
        const float ratio = std::min(std::abs(XMVectorGetX(XMVector3Dot(forward, world_rotation.r[2]))), 1.0f);
        const XMVECTOR up = XMVectorLerp(world_rotation.r[2], world_rotation.r[1], ratio);
        XMVECTOR right = XMVector3Cross(up, forward);
        // 上の向きと進む向きが重なるのは、部品の X に垂直なときだけ。
        right = XMVectorGetX(XMVector3LengthSq(right)) > 1e-12f ? XMVector3Normalize(right) : world_rotation.r[0];
        const XMMATRIX look(right, XMVector3Cross(forward, right), forward, XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f));
        XMFLOAT4X4 stored;
        XMStoreFloat4x4(&stored, XMMatrixMultiply(LoadMatrix(local), look));
        Matrix4x4 result;
        std::memcpy(result.m, &stored, sizeof(stored));
        return result;
    }
}

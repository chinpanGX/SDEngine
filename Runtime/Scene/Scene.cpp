#include "pch.h"
#include "Scene/Scene.h"

#include <atomic>

#include "Scene/Audio/AudioScene.h"
#include "Scene/Hierarchy.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/SceneMembership.h"

namespace SDEngine::Scene
{
    namespace
    {
        uint64_t NextSceneId() noexcept
        {
            static std::atomic<uint64_t> next{1};
            return next.fetch_add(1);
        }

        std::optional<uint32_t> ReadMembership(Entity entity)
        {
            return entity.Has<SceneMembership>() ? std::optional(entity.Read<SceneMembership>().load_index)
                                                 : std::nullopt;
        }
    }

    Scene::Scene() : id(NextSceneId())
    {
    }

    Scene::~Scene() = default;

    PhysicsScene* Scene::GetPhysicsScene() noexcept
    {
        return this->physics_scene.get();
    }

    PhysicsScene& Scene::GetOrCreatePhysicsScene()
    {
        if (this->physics_scene == nullptr)
        {
            this->physics_scene = std::make_unique<PhysicsScene>();
        }
        return *this->physics_scene;
    }

    AudioScene* Scene::GetAudioScene() noexcept
    {
        return this->audio_scene.get();
    }

    AudioScene& Scene::GetOrCreateAudioScene()
    {
        if (this->audio_scene == nullptr)
        {
            this->audio_scene = std::make_unique<AudioScene>(*this);
        }
        return *this->audio_scene;
    }

    ParticleScene* Scene::GetParticleScene() noexcept
    {
        return this->particle_scene.get();
    }

    ParticleScene& Scene::GetOrCreateParticleScene()
    {
        if (this->particle_scene == nullptr)
        {
            this->particle_scene = std::make_unique<ParticleScene>();
        }
        return *this->particle_scene;
    }

    uint64_t Scene::GetId() const noexcept
    {
        return this->id;
    }

    Result<Entity, SceneError> Scene::CreateEntity(const Guid& guid)
    {
        if (this->entities.contains(guid))
        {
            return std::unexpected(SceneError::DuplicateGuid);
        }
        const entt::entity handle = this->registry.create();
        this->registry.emplace<EntityGuid>(handle, EntityGuid{guid});
        this->registry.emplace<EntityRevision>(handle, EntityRevision{this->next_revision++});
        this->entities.emplace(guid, handle);
        this->root_order.push_back(guid);
        return Entity(*this, handle);
    }

    void Scene::DestroyEntity(Entity entity)
    {
        Check(entity.scene == this, "別の Scene の Entity を削除した");
        Check(entity.IsValid(), "無効な Entity を削除した");
        // 物理の部品を持つエンティティが消えたかは調べない。消すたびに、物理の検索に合わせ直させる。
        ++this->physics_revision;
        this->Detach(entity);

        // 子孫の GUID を幅優先で集める。消すと Children が読めなくなるので、先に集めてから消す。
        std::vector<Guid> doomed{entity.GetGuid()};
        for (uint32_t index = 0; index < doomed.size(); ++index)
        {
            const Entity current = *this->FindEntity(doomed[index]);
            if (current.Has<Children>())
            {
                const std::vector<Guid>& children = current.Read<Children>().children;
                doomed.insert(doomed.end(), children.begin(), children.end());
            }
        }
        for (const Guid& guid : doomed)
        {
            const entt::entity handle = this->entities.at(guid);
            this->entities.erase(guid);
            this->registry.destroy(handle);
        }
    }

    Guid Scene::Instantiate(const Guid& prefab, const Vector3& position, const Quaternion& rotation, const Guid& parent)
    {
        return this->entity_commands.Instantiate(prefab, position, rotation, parent);
    }

    void Scene::Destroy(const Guid& entity)
    {
        this->entity_commands.Destroy(entity);
    }

    void Scene::FlushEntityCommands(const Asset::PrefabTextSource& prefabs, const Asset::ScriptTypeSource& scripts)
    {
        this->entity_commands.Flush(*this, prefabs, scripts);
    }

    Result<void, SceneError> Scene::SetParent(Entity child, Entity parent, uint32_t index)
    {
        Check(child.scene == this && parent.scene == this, "別の Scene の Entity を親子にした");
        Check(child.IsValid() && parent.IsValid(), "無効な Entity を親子にした");

        // parent から根へ上り、child に当たれば輪になる。
        for (std::optional<Entity> ancestor = parent; ancestor.has_value();)
        {
            if (ancestor->GetGuid() == child.GetGuid())
            {
                return std::unexpected(SceneError::HierarchyCycle);
            }
            ancestor = ancestor->Has<Parent>() ? this->FindEntity(ancestor->Read<Parent>().parent) : std::nullopt;
        }

        this->Detach(child);
        child.Add(Parent{parent.GetGuid()});
        if (!parent.Has<Children>())
        {
            parent.Add(Children{});
        }
        std::vector<Guid>& siblings = parent.Get<Children>().children;
        siblings.insert(siblings.begin() + std::min(index, static_cast<uint32_t>(siblings.size())), child.GetGuid());

        // 子と子孫は、親のシーンの物になる。印は根と子孫で同じなので、child だけを比べる。
        if (const std::optional<uint32_t> load_index = ReadMembership(parent); ReadMembership(child) != load_index)
        {
            this->WriteMembership(child, load_index);
        }
        return {};
    }

    void Scene::MarkPersistent(Entity root)
    {
        Check(root.IsValid(), "無効な Entity に、切り替えで消さない印を付けた");
        Check(!root.Has<Parent>(), "根でない Entity に、切り替えで消さない印を付けた");
        root.scene->WriteMembership(root, PERSISTENT_LOAD_INDEX);
    }

    void Scene::MarkLoadIndex(Entity root, uint32_t load_index)
    {
        Check(root.IsValid(), "無効な Entity に、来たシーンの印を付けた");
        Check(!root.Has<Parent>(), "根でない Entity に、来たシーンの印を付けた");
        root.scene->WriteMembership(root, load_index);
    }

    void Scene::AssignUnmarked(uint32_t load_index)
    {
        // 印は根と子孫で同じなので、根だけを見る。印を付けても、根の並びは変わらない。
        for (const Guid& guid : this->root_order)
        {
            if (const Entity root = *this->FindEntity(guid); !root.Has<SceneMembership>())
            {
                this->WriteMembership(root, load_index);
            }
        }
        this->entity_commands.AssignUnmarked(load_index);
    }

    void Scene::WriteMembership(Entity top, std::optional<uint32_t> load_index)
    {
        std::vector<Guid> targets{top.GetGuid()};
        for (uint32_t index = 0; index < targets.size(); ++index)
        {
            const Entity current = *this->FindEntity(targets[index]);
            if (current.Has<Children>())
            {
                const std::vector<Guid>& children = current.Read<Children>().children;
                targets.insert(targets.end(), children.begin(), children.end());
            }
            if (ReadMembership(current) == load_index)
            {
                continue;
            }
            if (!load_index.has_value())
            {
                current.Remove<SceneMembership>();
            }
            else if (current.Has<SceneMembership>())
            {
                current.Get<SceneMembership>().load_index = *load_index;
            }
            else
            {
                current.Add(SceneMembership{.load_index = *load_index});
            }
        }
    }

    void Scene::MoveToRoot(Entity child, uint32_t index)
    {
        Check(child.scene == this, "別の Scene の Entity を根にした");
        Check(child.IsValid(), "無効な Entity を根にした");
        this->Detach(child);
        this->root_order.insert(this->root_order.begin() +
                                    std::min(index, static_cast<uint32_t>(this->root_order.size())),
                                child.GetGuid());
    }

    std::span<const Guid> Scene::GetRootGuids() const noexcept
    {
        return this->root_order;
    }

    void Scene::Detach(Entity entity)
    {
        const Guid guid = entity.GetGuid();
        if (!entity.Has<Parent>())
        {
            std::erase(this->root_order, guid);
            return;
        }
        const Entity parent = *this->FindEntity(entity.Read<Parent>().parent);
        std::vector<Guid>& siblings = parent.Get<Children>().children;
        std::erase(siblings, guid);
        if (siblings.empty())
        {
            parent.Remove<Children>();
        }
        entity.Remove<Parent>();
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

    std::optional<Entity> Scene::FindEntityByPickId(uint32_t pick_id)
    {
        if (pick_id == 0)
        {
            return std::nullopt;
        }
        const entt::entity handle = static_cast<entt::entity>(pick_id - 1u);
        // 世代まで合っている（今も生きている）ものだけ。
        if (!this->registry.valid(handle) || !this->registry.all_of<EntityGuid>(handle))
        {
            return std::nullopt;
        }
        return Entity(*this, handle);
    }

    uint32_t Scene::GetEntityCount() const noexcept
    {
        return static_cast<uint32_t>(this->entities.size());
    }

    std::optional<float> Scene::GetFixedFloatField(std::string_view type_name,
                                                   std::string_view field_name) const noexcept
    {
        for (const FixedFloatField& fixed : this->fixed_float_fields)
        {
            if (fixed.type_name == type_name && fixed.field_name == field_name)
            {
                return fixed.value;
            }
        }
        return std::nullopt;
    }

    void Scene::SetFixedFloatField(std::string_view type_name, std::string_view field_name, float value)
    {
        for (FixedFloatField& fixed : this->fixed_float_fields)
        {
            if (fixed.type_name == type_name && fixed.field_name == field_name)
            {
                fixed.value = value;
                return;
            }
        }
        this->fixed_float_fields.push_back(
            {.type_name = std::string(type_name), .field_name = std::string(field_name), .value = value});
    }
}

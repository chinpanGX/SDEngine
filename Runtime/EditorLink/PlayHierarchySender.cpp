#include "pch.h"
#include "EditorLink/PlayHierarchySender.h"

#include <algorithm>
#include <unordered_map>

#include "Core/Reflection/TypeRegistry.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/SceneMembership.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        constexpr int32_t PERSISTENT_HANDLE = -1;
        constexpr std::string_view PERSISTENT_NAME = "DontDestroyOnLoad";
        constexpr std::string_view ENTITY_INFO_TYPE = "EntityInfo";
        constexpr uint64_t HASH_SEED = 14695981039346656037ull;
        constexpr uint64_t HASH_PRIME = 1099511628211ull;

        // values の最長の増加部分列に入る要素に、真を付ける。
        [[nodiscard]] std::vector<bool> FindLongestIncreasing(const std::vector<int32_t>& values)
        {
            std::vector<uint32_t> tails;
            std::vector<int32_t> previous(values.size(), -1);
            for (uint32_t position = 0; position < values.size(); ++position)
            {
                const auto found =
                    std::lower_bound(tails.begin(), tails.end(), values[position],
                                     [&values](uint32_t tail, int32_t value) { return values[tail] < value; });
                previous[position] = found == tails.begin() ? -1 : static_cast<int32_t>(*(found - 1));
                if (found == tails.end())
                {
                    tails.push_back(position);
                }
                else
                {
                    *found = position;
                }
            }
            std::vector<bool> is_kept(values.size(), false);
            for (int32_t position = tails.empty() ? -1 : static_cast<int32_t>(tails.back()); position >= 0;
                 position = previous[static_cast<size_t>(position)])
            {
                is_kept[static_cast<size_t>(position)] = true;
            }
            return is_kept;
        }
    }

    PlayHierarchySender::PlayHierarchySender(SendFunction send_function) : send(std::move(send_function))
    {
    }

    bool PlayHierarchySender::Update(Clock::time_point now, Scene::Scene& scene,
                                     const Scene::SceneManager& scene_manager, Scene::PlayState state)
    {
        if (state == Scene::PlayState::Stopped)
        {
            this->has_snapshot = false;
            this->last_checked.reset();
            return false;
        }
        if (this->last_checked && now - *this->last_checked < MIN_INTERVAL)
        {
            return false;
        }
        this->last_checked = now;

        const bool is_reset = !this->has_snapshot || this->scene_id != scene.GetId();
        if (!this->has_snapshot)
        {
            this->CollectTypes();
        }
        this->ResolveRootScenes(scene, scene_manager);
        if (!is_reset && this->AreHeadersSame(scene_manager) && this->IsTreeSame(scene, scene_manager))
        {
            return false;
        }
        this->Rebuild(scene, scene_manager, is_reset);
        return true;
    }

    void PlayHierarchySender::CollectTypes()
    {
        this->types.clear();
        for (const Scene::ComponentOps& ops : Scene::ComponentRegistry::Get().GetAll())
        {
            const auto info = TypeRegistry::Get().FindComponent(ops.GetTypeName());
            if (info && !info->get().runtime_only && ops.GetTypeName() != ENTITY_INFO_TYPE)
            {
                this->types.push_back(&ops);
            }
        }
    }

    void PlayHierarchySender::ResolveRootScenes(Scene::Scene& scene, const Scene::SceneManager& scene_manager)
    {
        const std::span<const Guid> roots = scene.GetRootGuids();
        const int32_t active = static_cast<int32_t>(scene_manager.GetActiveScene().handle);
        const uint32_t scene_count = scene_manager.GetSceneCount();
        this->root_scenes.clear();
        this->has_persistent_root = false;
        for (const Guid& root : roots)
        {
            // 印の無いものと、もう一覧に無いシーンの印のものは、今のシーンの物として出す。
            int32_t handle = active;
            const Scene::Entity entity = *scene.FindEntity(root);
            if (entity.Has<Scene::SceneMembership>())
            {
                const uint32_t load_index = entity.Read<Scene::SceneMembership>().load_index;
                if (load_index == Scene::PERSISTENT_LOAD_INDEX)
                {
                    handle = PERSISTENT_HANDLE;
                    this->has_persistent_root = true;
                }
                else
                {
                    for (uint32_t index = 0; index < scene_count; ++index)
                    {
                        if (scene_manager.GetSceneAt(index)->handle == load_index)
                        {
                            handle = static_cast<int32_t>(load_index);
                            break;
                        }
                    }
                }
            }
            this->root_scenes.push_back(handle);
        }
    }

    bool PlayHierarchySender::AreHeadersSame(const Scene::SceneManager& scene_manager) const
    {
        const uint32_t scene_count = scene_manager.GetSceneCount();
        if (this->headers.size() != scene_count + (this->has_persistent_root ? 1u : 0u))
        {
            return false;
        }
        const uint32_t active = scene_manager.GetActiveScene().handle;
        for (uint32_t index = 0; index < scene_count; ++index)
        {
            const Scene::SceneInfo& info = *scene_manager.GetSceneAt(index);
            const Header& header = this->headers[index];
            if (header.handle != static_cast<int32_t>(info.handle) || header.is_loaded != info.is_loaded ||
                header.is_active != (info.handle == active) || header.name != info.name)
            {
                return false;
            }
        }
        return !this->has_persistent_root || this->headers.back().handle == PERSISTENT_HANDLE;
    }

    template <typename Visitor>
    bool PlayHierarchySender::Walk(Scene::Scene& scene, const Scene::SceneManager& scene_manager, Visitor&& visit)
    {
        const std::span<const Guid> roots = scene.GetRootGuids();
        const uint32_t scene_count = scene_manager.GetSceneCount();
        int32_t root_index = 0;
        for (uint32_t pass = 0; pass <= scene_count; ++pass)
        {
            const int32_t handle =
                pass < scene_count ? static_cast<int32_t>(scene_manager.GetSceneAt(pass)->handle) : PERSISTENT_HANDLE;
            for (size_t root = 0; root < roots.size(); ++root)
            {
                if (this->root_scenes[root] != handle)
                {
                    continue;
                }
                this->stack.clear();
                this->stack.push_back({.id = roots[root], .parent = {}, .scene = handle, .index = root_index++});
                while (!this->stack.empty())
                {
                    const Visit current = this->stack.back();
                    this->stack.pop_back();
                    const Scene::Entity entity = *scene.FindEntity(current.id);
                    if (!visit(entity, current))
                    {
                        return false;
                    }
                    if (entity.Has<Scene::Children>())
                    {
                        const std::vector<Guid>& children = entity.Read<Scene::Children>().children;
                        for (size_t child = children.size(); child-- > 0;)
                        {
                            this->stack.push_back({.id = children[child],
                                                   .parent = current.id,
                                                   .scene = handle,
                                                   .index = static_cast<int32_t>(child)});
                        }
                    }
                }
            }
        }
        return true;
    }

    uint64_t PlayHierarchySender::HashTypes(const Scene::Entity& entity) const
    {
        uint64_t hash = HASH_SEED;
        for (size_t type = 0; type < this->types.size(); ++type)
        {
            if (this->types[type]->Has(entity))
            {
                hash = (hash ^ (type + 1)) * HASH_PRIME;
            }
        }
        return hash;
    }

    bool PlayHierarchySender::IsTreeSame(Scene::Scene& scene, const Scene::SceneManager& scene_manager)
    {
        size_t position = 0;
        const bool is_same = this->Walk(scene, scene_manager, [&](const Scene::Entity& entity, const Visit& current) {
            if (position >= this->records.size())
            {
                return false;
            }
            Record& record = this->records[position++];
            if (record.id != current.id || record.parent != current.parent || record.scene != current.scene)
            {
                return false;
            }
            // 名前と有効は、世代番号が進まない書き方でも拾うために、毎回比べる。文字列は作らない。
            const bool has_info = entity.Has<Scene::EntityInfo>();
            const Scene::EntityInfo* info = has_info ? &entity.Read<Scene::EntityInfo>() : nullptr;
            if (record.is_active != (info == nullptr || static_cast<bool>(info->is_active)) ||
                record.name != (info == nullptr ? std::string_view() : std::string_view(info->name)))
            {
                return false;
            }
            const uint64_t revision = entity.GetRevision();
            if (revision != record.revision)
            {
                // 型の増減は、必ず世代番号を進める。進んだものだけ、型を調べ直す。
                if (this->HashTypes(entity) != record.type_hash)
                {
                    return false;
                }
                record.revision = revision;
            }
            return true;
        });
        return is_same && position == this->records.size();
    }

    void PlayHierarchySender::Rebuild(Scene::Scene& scene, const Scene::SceneManager& scene_manager, bool is_reset)
    {
        std::vector<Record> current;
        current.reserve(scene.GetEntityCount());
        this->Walk(scene, scene_manager, [&](const Scene::Entity& entity, const Visit& visit) {
            Record record{.id = visit.id, .parent = visit.parent, .scene = visit.scene, .index = visit.index};
            record.revision = entity.GetRevision();
            if (entity.Has<Scene::EntityInfo>())
            {
                const Scene::EntityInfo& info = entity.Read<Scene::EntityInfo>();
                record.name = info.name;
                record.is_active = info.is_active;
            }
            record.type_hash = this->HashTypes(entity);
            current.push_back(std::move(record));
            return true;
        });

        PlayHierarchy message;
        message.reset = is_reset;
        std::vector<bool> is_sent(current.size(), is_reset);
        if (!is_reset)
        {
            std::unordered_map<Guid, uint32_t, GuidHash> now_by_id;
            now_by_id.reserve(current.size());
            for (uint32_t position = 0; position < current.size(); ++position)
            {
                now_by_id.emplace(current[position].id, position);
            }
            std::unordered_map<Guid, const Record*, GuidHash> before_by_id;
            before_by_id.reserve(this->records.size());
            for (const Record& record : this->records)
            {
                before_by_id.emplace(record.id, &record);
                // 親も消えたものは書かない。受ける側が、親と一緒に消すため。
                if (!now_by_id.contains(record.id) && (record.parent == Guid() || now_by_id.contains(record.parent)))
                {
                    message.removed.push_back(record.id.ToString());
                }
            }

            // 親ごとの、動いていない子の候補。値は、今の並びの順に、前の並びの中の位置。
            struct Siblings
            {
                std::vector<uint32_t> positions;
                std::vector<int32_t> old_indices;
            };
            std::unordered_map<Guid, Siblings, GuidHash> siblings_by_parent;
            for (uint32_t position = 0; position < current.size(); ++position)
            {
                const Record& record = current[position];
                const auto found = before_by_id.find(record.id);
                if (found == before_by_id.end() || found->second->parent != record.parent ||
                    found->second->scene != record.scene || found->second->name != record.name ||
                    found->second->is_active != record.is_active || found->second->type_hash != record.type_hash)
                {
                    is_sent[position] = true;
                    continue;
                }
                Siblings& siblings = siblings_by_parent[record.parent];
                siblings.positions.push_back(position);
                siblings.old_indices.push_back(found->second->index);
            }
            // 送る数を最小にするため、前と同じ順に並ぶ最長の組を残し、ほかを送る。
            for (const auto& [parent, siblings] : siblings_by_parent)
            {
                const std::vector<bool> is_kept = FindLongestIncreasing(siblings.old_indices);
                for (size_t child = 0; child < is_kept.size(); ++child)
                {
                    if (!is_kept[child])
                    {
                        is_sent[siblings.positions[child]] = true;
                    }
                }
            }
        }

        this->headers.clear();
        const uint32_t active = scene_manager.GetActiveScene().handle;
        for (uint32_t index = 0; index < scene_manager.GetSceneCount(); ++index)
        {
            const Scene::SceneInfo& info = *scene_manager.GetSceneAt(index);
            this->headers.push_back({.handle = static_cast<int32_t>(info.handle),
                                     .name = info.name,
                                     .is_loaded = info.is_loaded,
                                     .is_active = info.handle == active});
        }
        if (this->has_persistent_root)
        {
            this->headers.push_back({.handle = PERSISTENT_HANDLE, .name = std::string(PERSISTENT_NAME)});
        }
        for (const Header& header : this->headers)
        {
            message.scenes.push_back({.handle = header.handle,
                                      .name = header.name,
                                      .is_loaded = header.is_loaded,
                                      .is_active = header.is_active});
        }

        const auto flush = [&](bool has_more) {
            message.more = has_more;
            this->send(MakeEnvelope(message));
            message.reset = false;
            message.removed.clear();
            message.entities.clear();
        };
        for (uint32_t position = 0; position < current.size(); ++position)
        {
            if (!is_sent[position])
            {
                continue;
            }
            if (message.entities.size() == MAX_ENTITIES_PER_MESSAGE)
            {
                flush(true);
            }
            const Record& record = current[position];
            PlayEntityItem item{.id = record.id.ToString(),
                                .parent = record.parent == Guid() ? std::string() : record.parent.ToString(),
                                .index = record.index,
                                .scene = record.scene,
                                .name = record.name,
                                .is_active = record.is_active};
            const Scene::Entity entity = *scene.FindEntity(record.id);
            for (const Scene::ComponentOps* ops : this->types)
            {
                if (ops->Has(entity))
                {
                    item.components.emplace_back(ops->GetTypeName());
                }
            }
            message.entities.push_back(std::move(item));
        }
        flush(false);

        this->records = std::move(current);
        this->scene_id = scene.GetId();
        this->has_snapshot = true;
    }
}

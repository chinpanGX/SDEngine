#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <entt/entt.hpp>

#include "Core/Guid.h"
#include "Core/Result.h"
#include "Scene/Entity.h"
#include "Scene/SceneError.h"

namespace SDEngine::Scene
{
    // エンティティとコンポーネントのワールド。EnTT の registry を中に持つ薄いラッパ（D-ENG-06）。
    // Entity が指すので、コピーも移動もしない。
    class Scene
    {
      public:
        Scene() = default;
        Scene(const Scene&) = delete;
        Scene& operator=(const Scene&) = delete;
        Scene(Scene&&) = delete;
        Scene& operator=(Scene&&) = delete;
        ~Scene() = default;

        // 生きているエンティティと同じ GUID は DuplicateGuid で断る。
        // 削除したあとに同じ GUID で作るのは許す（Undo で同じ ID を復元する。U-04）。
        [[nodiscard]] Result<Entity, SceneError> CreateEntity(const Guid& guid);

        // 子孫も消す。無効な Entity や、別の Scene の Entity を渡すのはバグとして止める。
        void DestroyEntity(Entity entity);

        // child を parent の子にして、兄弟の index 番目に入れる（index が兄弟の数以上なら末尾）。すでに子なら並べ替え。
        // 親子が輪になる（parent が child 自身か子孫）ときは HierarchyCycle で断り、何も変えない。
        // 無効な Entity や、別の Scene の Entity を渡すのはバグとして止める。
        [[nodiscard]] Result<void, SceneError> SetParent(Entity child, Entity parent, uint32_t index);

        // child を根にして、根の並びの index 番目に入れる（index が根の数以上なら末尾）。
        void MoveToRoot(Entity child, uint32_t index);

        // 根のエンティティの並び順（Hierarchy の一番上。Q-ECS-05）。次にシーンを変えるまで使える。
        [[nodiscard]] std::span<const Guid> GetRootGuids() const noexcept;

        [[nodiscard]] std::optional<Entity> FindEntity(const Guid& guid);

        [[nodiscard]] uint32_t GetEntityCount() const noexcept;

      private:
        friend class Entity;

        // 親（または根の並び）から外す。Parent と、空になった Children を消す。
        void Detach(Entity entity);

        entt::registry registry;
        // GUID から entity を引く表（U-04）。entity から GUID は EntityGuid で引く。
        std::unordered_map<Guid, entt::entity, GuidHash> entities;
        std::vector<Guid> root_order;
    };
}

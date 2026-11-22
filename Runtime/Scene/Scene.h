#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>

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

        // 無効な Entity や、別の Scene の Entity を渡すのはバグとして止める。
        void DestroyEntity(Entity entity);

        [[nodiscard]] std::optional<Entity> FindEntity(const Guid& guid);

        [[nodiscard]] uint32_t GetEntityCount() const noexcept;

      private:
        friend class Entity;

        entt::registry registry;
        // GUID から entity を引く表（U-04）。entity から GUID は EntityGuid で引く。
        std::unordered_map<Guid, entt::entity, GuidHash> entities;
    };
}

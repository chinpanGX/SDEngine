#pragma once

#include <concepts>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <entt/entt.hpp>

#include "Core/Guid.h"
#include "Core/Result.h"
#include "Scene/Entity.h"
#include "Scene/RenderSettings.h"
#include "Scene/SceneError.h"

namespace SDEngine::Scene
{
    // エンティティとコンポーネントのワールド。EnTT の registry を中に持つ薄いラッパ。
    // Entity が指すので、コピーも移動もしない。
    class Scene
    {
      public:
        Scene();
        Scene(const Scene&) = delete;
        Scene& operator=(const Scene&) = delete;
        Scene(Scene&&) = delete;
        Scene& operator=(Scene&&) = delete;
        ~Scene() = default;

        // 生きているエンティティと同じ GUID は DuplicateGuid で断る。
        // 削除したあとに同じ GUID で作るのは許す（Undo で同じ ID を復元する）。
        [[nodiscard]] Result<Entity, SceneError> CreateEntity(const Guid& guid);

        // 子孫も消す。無効な Entity や、別の Scene の Entity を渡すのはバグとして止める。
        void DestroyEntity(Entity entity);

        // child を parent の子にして、兄弟の index 番目に入れる（index が兄弟の数以上なら末尾）。すでに子なら並べ替え。
        // 親子が輪になる（parent が child 自身か子孫）ときは HierarchyCycle で断り、何も変えない。
        // 無効な Entity や、別の Scene の Entity を渡すのはバグとして止める。
        [[nodiscard]] Result<void, SceneError> SetParent(Entity child, Entity parent, uint32_t index);

        // child を根にして、根の並びの index 番目に入れる（index が根の数以上なら末尾）。
        void MoveToRoot(Entity child, uint32_t index);

        // 根のエンティティの並び順（Hierarchy の一番上）。次にシーンを変えるまで使える。
        [[nodiscard]] std::span<const Guid> GetRootGuids() const noexcept;

        [[nodiscard]] std::optional<Entity> FindEntity(const Guid& guid);

        // Entity::GetPickId の番号から、生きているエンティティを引く。0、削除済み、世代が違う（同じ場所に作り直した）
        // 番号は nullopt（ID バッファの古い画素が、別のエンティティを指さないため）。
        [[nodiscard]] std::optional<Entity> FindEntityByPickId(uint32_t pick_id);

        [[nodiscard]] uint32_t GetEntityCount() const noexcept;

        // この Scene を区別する番号（プロセスの中で重ならない）。digest のキャッシュが、別の Scene
        // の値を使わないために読む。
        [[nodiscard]] uint64_t GetId() const noexcept;

        // シーンの描画の設定（RenderSettings）。
        [[nodiscard]] const RenderSettings& GetRenderSettings() const noexcept
        {
            return this->render_settings;
        }
        void SetRenderSettings(const RenderSettings& settings) noexcept
        {
            this->render_settings = settings;
        }

        // 固定した Time Of Day の時刻（FR-DEMO-02）。値があるあいだ、TimeOfDaySystem は時刻を進めず、この値にする。
        // ヘッドレスの検証のための状態で、シーンのファイルには書かない。
        [[nodiscard]] std::optional<float> GetFixedTimeOfDay() const noexcept
        {
            return this->fixed_time_of_day;
        }
        void SetFixedTimeOfDay(std::optional<float> time) noexcept
        {
            this->fixed_time_of_day = time;
        }

        // T を持つエンティティを、T が追加された順に function(Entity) へ渡す。T を消すと、最後に追加した 1 つが空いた
        // 位置に入るので、消したあとの順番は追加順と変わることがある。
        // function の中で T の追加と削除、エンティティの作成と削除はしない。ヒープを確保しない。
        template <typename T, typename Function>
            requires Component<T> && std::invocable<Function&, Entity>
        void ForEach(Function&& function)
        {
            // EnTT の begin() は新しい方から回るので、古い方から回すために rbegin() を使う。
            // storage<T>() 自体の rbegin() は、エンティティではなく T の値を回る。
            const entt::sparse_set& storage = this->registry.storage<T>();
            for (auto it = storage.rbegin(); it != storage.rend(); ++it)
            {
                function(Entity(*this, *it));
            }
        }

      private:
        friend class Entity;

        // 親（または根の並び）から外す。Parent と、空になった Children を消す。
        void Detach(Entity entity);

        // Entity の世代番号に使う通し番号（EntityRevision）。1 から。
        uint64_t next_revision = 1;
        uint64_t id = 0;
        RenderSettings render_settings;
        std::optional<float> fixed_time_of_day;

        entt::registry registry;
        // GUID から entity を引く表。entity から GUID は EntityGuid で引く。
        std::unordered_map<Guid, entt::entity, GuidHash> entities;
        std::vector<Guid> root_order;
    };
}

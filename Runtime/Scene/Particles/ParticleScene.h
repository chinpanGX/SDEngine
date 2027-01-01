#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <entt/entt.hpp>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "Scene/Entity.h"
#include "Scene/Particles/ParticleCollision.h"
#include "Scene/Particles/ParticleCollisionEvents.h"
#include "Scene/Particles/ParticleSimulation.h"
#include "Scene/Particles/ParticleSubEmission.h"

namespace SDEngine::Scene
{
    class Scene;

    enum class ParticlePlayState : uint8_t
    {
        Stopped,
        Playing,
        Paused,
    };

    // 警告かエラーを、部品ごとに 1 回だけ出す理由。
    enum class ParticleWarningReason : uint8_t
    {
        Destroyed,
        NoParticleSystem,
        Disabled,
        // Velocity over Lifetime の X、Y、Z の決め方が違う。
        MixedVelocityModes,
        // 1 フレームの当たりの知らせが、上限を超えた。
        TooManyCollisionEvents,
        // Sub Emitters の行をたどると、自分に戻る。
        SubEmitterCycle,
        // 1 フレームの Sub Emitters の要求が、上限を超えた。
        TooManySubSpawns,
    };

    // 部品 1 つの、粒と再生の状態。
    struct ParticleInstance
    {
        // GetPickId の値から 1 を引いたもの。世代を含むので、同じ GUID で作り直したものとは別になる。
        entt::entity entity = entt::null;
        ParticleSimulation simulation;
        ParticlePlayState play_state = ParticlePlayState::Stopped;
        // 種を決めて、粒の配列を持っている。偽なら、時刻だけを戻して出し直すことはできない。
        bool has_started = false;
        // 一時停止からの再生で、続きからではなく、時刻 0 から出し直す。
        bool restarts_on_play = false;
        // この再生の Stop Action を、まだ行っていない。
        bool is_stop_action_pending = false;
        // 最後に調べたとき、ほかの部品の Sub Emitters に登録されていた。
        bool is_registered = false;
        // 前のフレームの、位置と回転だけの行列。通った道に並べるために使う。
        Matrix4x4 previous_world;
        bool has_previous_world = false;
        // 部品か親が無効になったことを、次のフレームで見分ける。
        bool was_active = false;
        // Scaling Mode で決まる、粒の大きさに掛ける拡大。描く側が、X を幅、Y を高さに使う。
        // Z は使わない。毎フレーム、今の拡大から決める。
        Vector3 size_scale{1.0f, 1.0f, 1.0f};
        // 粒の位置に、描くとき掛ける拡大。Simulation Space が World なら 1。
        Vector3 position_scale{1.0f, 1.0f, 1.0f};
    };

    // エンティティごとの粒を持つ。Scene が 1 つ持つ。
    class ParticleScene
    {
      public:
        [[nodiscard]] ParticleInstance* Find(entt::entity entity) noexcept;
        [[nodiscard]] const ParticleInstance* Find(entt::entity entity) const noexcept;
        ParticleInstance& GetOrCreate(entt::entity entity);
        // 無ければ何もしない。前に受け取った行の参照は、使えなくなる。
        void Remove(entt::entity entity);
        // 部品かエンティティが無くなった行を消す。
        void RemoveMissing(Scene& scene);
        [[nodiscard]] std::span<const ParticleInstance> GetInstances() const noexcept;
        [[nodiscard]] std::span<ParticleInstance> GetInstances() noexcept;

        // 初めての組なら、記録して真を返す。毎フレーム呼ばれても、警告を 1 回だけにするため。
        [[nodiscard]] bool RecordWarning(Entity entity, ParticleWarningReason reason);
        void ForgetWarnings(Entity entity);
        // 子孫を回る作業用の配列。毎フレーム確保しないように、容量を使い回す。
        [[nodiscard]] std::vector<Guid>& GetWalkStack() noexcept;
        // 当たる面を集める作業用の配列。容量を使い回す。
        [[nodiscard]] std::vector<ParticlePlane>& GetPlanes() noexcept;

        // どの部品が、どの部品の Sub Emitters に登録されているか。更新のあいだだけ作ってある。
        [[nodiscard]] ParticleSubEmitterLinks& GetSubEmitterLinks() noexcept;
        // 次の 4 つは、Sub Emitters の作業用。配列は容量を使い回す。
        [[nodiscard]] std::vector<ParticleSubSpawn>& GetSubSpawns() noexcept;
        [[nodiscard]] std::vector<ParticleSubTarget>& GetSubTargets() noexcept;
        [[nodiscard]] std::vector<entt::entity>& GetLinkEntities() noexcept;
        // このフレームで、要求の上限を超えたか。
        [[nodiscard]] bool& GetIsSubSpawnsFull() noexcept;
        // フレームの初めに、要求を空にする。
        void ClearSubSpawns() noexcept;

        // 前の更新の知らせを捨て、更新の外でたまった知らせを読めるようにする。
        void BeginUpdate() noexcept;
        void EndUpdate() noexcept;
        // 上限に届いていれば、捨てて偽を返す。
        [[nodiscard]] bool AddCollisionEvent(const ParticleCollisionEvent& event);
        [[nodiscard]] std::span<const ParticleCollisionEvent> GetCollisionEvents() const noexcept;

      private:
        struct Warning
        {
            Entity entity;
            ParticleWarningReason reason;
            bool operator==(const Warning&) const = default;
        };

        // 無ければ instances の数を返す。
        [[nodiscard]] uint32_t FindIndex(entt::entity entity) const noexcept;

        // ForEach で回る順に並ぶ。
        std::vector<ParticleInstance> instances;
        // 前に見つけた行の次。毎フレーム同じ順で引くので、ここから探す。
        size_t next_index = 0;
        std::vector<Warning> warnings;
        std::vector<Guid> walk_stack;
        std::vector<ParticlePlane> planes;
        // 読む側に返す知らせ。
        std::vector<ParticleCollisionEvent> collision_events;
        // 更新の外で始めた Prewarm の知らせ。返す並びに足すと、次の更新の初めに消えるので、分けて持つ。
        std::vector<ParticleCollisionEvent> pending_collision_events;
        bool is_updating = false;
        ParticleSubEmitterLinks sub_emitter_links;
        std::vector<ParticleSubSpawn> sub_spawns;
        std::vector<ParticleSubTarget> sub_targets;
        std::vector<entt::entity> link_entities;
        bool is_sub_spawns_full = false;
    };
}

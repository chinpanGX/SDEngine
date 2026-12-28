#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <entt/entt.hpp>

#include "Core/Math.h"
#include "Scene/Particles/ParticleSimulation.h"

namespace SDEngine::Scene
{
    class Scene;

    enum class ParticlePlayState : uint8_t
    {
        Stopped,
        Playing,
        Paused,
    };

    // 部品 1 つの、粒と再生の状態。
    struct ParticleInstance
    {
        // GetPickId の値から 1 を引いたもの。世代を含むので、同じ GUID で作り直したものとは別になる。
        entt::entity entity = entt::null;
        ParticleSimulation simulation;
        ParticlePlayState play_state = ParticlePlayState::Stopped;
        // この再生の Stop Action を、まだ行っていない。
        bool is_stop_action_pending = false;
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
        // 部品かエンティティが無くなった行を消す。
        void RemoveMissing(Scene& scene);
        [[nodiscard]] std::span<const ParticleInstance> GetInstances() const noexcept;

      private:
        // 無ければ instances の数を返す。
        [[nodiscard]] uint32_t FindIndex(entt::entity entity) const noexcept;

        // ForEach で回る順に並ぶ。
        std::vector<ParticleInstance> instances;
        // 前に見つけた行の次。毎フレーム同じ順で引くので、ここから探す。
        size_t next_index = 0;
    };
}

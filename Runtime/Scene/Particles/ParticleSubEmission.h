#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <entt/entt.hpp>

#include "Core/Math.h"
#include "Scene/Particles/ParticleSystem.h"

namespace SDEngine::Scene
{
    class Scene;

    // 1 フレームの要求の上限。つながりが長いときに、数が増え続けるのを防ぐ。
    inline constexpr size_t MAX_PARTICLE_SUB_SPAWNS = 65536;

    // 親の粒から出す粒 1 つ分の要求。位置と速度は世界の座標。
    struct ParticleSubSpawn
    {
        // 出す部品の行の番号。
        entt::entity target = entt::null;
        Vector3 position;
        // 親の粒の、足す速度も含む速度。0 なら、出す部品の向きのまま。
        Vector3 velocity;
        // 出した時刻から、フレームの終わりまでの割合。0 なら、フレームの終わりに出た。
        // 粒の年齢は、これに、出す部品の 1 フレームの秒数を掛けたもの。
        float remaining_ratio = 0.0f;
        // Start の曲線を引く進み。親の粒の寿命の進み。
        float progress = 0.0f;
        // 引き継がない項目では、色は白、大きさと寿命は 1、回転は 0。
        Color color{1.0f, 1.0f, 1.0f, 1.0f};
        float size = 1.0f;
        float rotation = 0.0f;
        float lifetime = 1.0f;
        // 要求をまとめた数。Burst の粒を 1 件にする。
        uint32_t count = 1;
    };

    // 親の部品の、使える 1 行。指すものは、1 回の更新のあいだだけ使える。
    struct ParticleSubTarget
    {
        entt::entity target = entt::null;
        // 出す部品と、親の行。
        const ParticleSystem* system = nullptr;
        const ParticleSubEmitter* settings = nullptr;
        // 親の sub_emitters の中の番号。乱数の種に使う。
        uint32_t row_index = 0;
    };

    // 親の粒から要求を作るときの入力。1 刻みごとに作る。
    struct ParticleSubOutput
    {
        std::span<const ParticleSubTarget> targets;
        // 粒の空間から世界へ。位置と回転だけ。World の粒では単位の行列。刻みの初めと終わり。
        Matrix4x4 previous_to_world;
        Matrix4x4 to_world;
        // 行列の前に、位置と速度に掛ける拡大。World の粒では 1。
        Vector3 scale{1.0f, 1.0f, 1.0f};
        // この刻みの、フレームの中での割合。4 刻みの 2 つ目なら 0.25 と 0.5。
        float frame_begin = 0.0f;
        float frame_end = 1.0f;
        // 上限を超えたら足さず、is_full を真にする。
        std::vector<ParticleSubSpawn>* spawns = nullptr;
        bool* is_full = nullptr;
    };

    // どの部品が、どの部品を出すか。番号だけを持つ。配列の容量は使い回す。
    class ParticleSubEmitterLinks
    {
      public:
        struct Link
        {
            entt::entity parent = entt::null;
            entt::entity target = entt::null;
            uint32_t row_index = 0;
        };

        // entities の中だけで表を作る。無効な親と、Sub Emitters がオフの親は飛ばす。
        void Build(Scene& scene, std::span<const entt::entity> entities);
        // 作っていない状態に戻す。
        void Clear();
        [[nodiscard]] bool IsBuilt() const noexcept;
        // 輪の行でも、登録されていれば真。
        [[nodiscard]] bool IsRegistered(entt::entity entity) const noexcept;
        // 登録した親の全部が、Build のときに一時停止なら真。
        [[nodiscard]] bool AreParentsPaused(entt::entity entity) const noexcept;
        // 使える行だけ。輪の行は入らない。
        [[nodiscard]] std::span<const Link> GetLinks(entt::entity parent) const noexcept;
        // 輪の行を持つ親。同じ親は 1 度だけ。
        [[nodiscard]] std::span<const entt::entity> GetCycleParents() const noexcept;

      private:
        struct Registration
        {
            entt::entity entity = entt::null;
            bool are_parents_paused = false;
        };

        void CollectLinks(Scene& scene);
        void CollectRegistrations(Scene& scene);
        // 輪の行を links から外し、その親を cycle_parents に入れる。
        void RemoveCycles();
        // link の相手からたどって、link の親に戻れるか。visit は、呼ぶたびに違う値。
        [[nodiscard]] bool IsCycle(const Link& link, uint32_t visit);
        [[nodiscard]] const Registration* FindRegistration(entt::entity entity) const noexcept;

        // 番号の順。
        std::vector<entt::entity> nodes;
        // parent の番号の順。
        std::vector<Link> links;
        // entity の番号の順。
        std::vector<Registration> registrations;
        std::vector<entt::entity> cycle_parents;
        // links と同じ並び。輪の行なら 1。
        std::vector<uint8_t> cycle_marks;
        std::vector<entt::entity> walk_stack;
        // nodes と同じ並び。最後に通ったときの visit。同じ部品を 2 度通らず、輪の中でも止まるため。
        std::vector<uint32_t> visits;
        bool is_built = false;
    };

    // 粒を出す向き。Z の軸が、親の粒の進む向きになる。
    // world と local は、出す部品の世界の回転と、親のエンティティから見た回転。どちらも平行移動は 0。
    [[nodiscard]] Matrix4x4 ComputeSubEmitterRotation(const Vector3& velocity, const Matrix4x4& world,
                                                      const Matrix4x4& local);
}

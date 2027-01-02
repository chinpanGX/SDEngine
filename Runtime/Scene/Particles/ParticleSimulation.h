#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "Core/Math.h"
#include "Scene/Particles/ParticleEmission.h"

namespace SDEngine::Scene
{
    struct ParticleCollider;
    struct ParticleSubOutput;
    struct ParticleSubSpawn;

    // 絶対値がこれより小さい拡大では割らない。
    inline constexpr float MIN_POSITION_SCALE = 0.000001f;

    // 1 回に進める秒数の上限。長いフレームでも、粒の動きが短いフレームと同じになるように分ける。
    inline constexpr float MAX_PARTICLE_STEP_SECONDS = 0.03f;
    // 1 フレームに分ける回数の上限。極端に長いフレームで、止まったように見えるのを防ぐ。
    inline constexpr float MAX_PARTICLE_STEP_COUNT = 10000.0f;

    struct Particle
    {
        Vector3 position;
        Vector3 velocity;
        float age = 0.0f;
        float lifetime = 0.0f;
        float start_size = 1.0f;
        // 度。
        float rotation = 0.0f;
        Color start_color;
        // over lifetime の割合を、項目ごとに引くための種。
        // 自分で作った粒では、粒ごとに違う値を入れる。同じ値だと、寿命での乱数がそろう。
        uint32_t seed = 0;
        // 直前の刻みで、位置を変えるときだけ足した速度。次の刻みで書き直す。
        Vector3 added_velocity;
        // Mesh を回す軸。部品から見た向き。長さ 1。
        Vector3 rotation_axis{0.0f, 1.0f, 0.0f};
    };

    // 1 回の更新に渡す値。行列は、Local なら単位の行列、World ならエンティティの位置と回転だけの行列。
    // 拡大は行列に入れない。粒を出すときに掛ける拡大だけを渡す。描くときに掛ける拡大は、再生の側が持つ。
    struct ParticleStep
    {
        // Simulation Speed を掛けたあとの秒数。掛けるのは再生の側で、粒の計算の中では掛けない。
        float delta_seconds = 0.0f;
        // 粒の空間の向きと大きさ。行列も拡大も掛けない。
        Vector3 gravity;
        // 1 回の更新の初めの行列。World の粒を、通った道に並べるために使う。
        Matrix4x4 previous_emitter;
        // 1 回の更新の終わりの行列。
        Matrix4x4 emitter;
        Vector3 position_scale{1.0f, 1.0f, 1.0f};
        Vector3 velocity_scale{1.0f, 1.0f, 1.0f};
        // この更新でエンティティが動いた長さ（m）。Local では行列が動かないので、世界での長さを別に渡す。
        float moved_distance = 0.0f;
        // 部品の空間の値と、世界の空間の値を、粒の空間に移す。部品の拡大を掛け、向きを合わせる。平行移動は 0。
        Matrix4x4 local_value_to_particle;
        Matrix4x4 world_value_to_particle;
        // 当たらない部品では空。
        const ParticleCollider* collider = nullptr;
        // Sub Emitters の使える行が無い部品では空。
        const ParticleSubOutput* sub_output = nullptr;
    };

    [[nodiscard]] Matrix4x4 RemoveTranslation(Matrix4x4 matrix);

    // 位置と回転だけの行列の間を取る。ratio が 0 なら previous、1 なら current。
    [[nodiscard]] Matrix4x4 InterpolateEmitter(const Matrix4x4& previous, const Matrix4x4& current, float ratio);

    // 粒の配列と、1 回の更新。
    class ParticleSimulation
    {
      public:
        // 粒の配列を確保し、時刻を 0 に戻す。Prewarm ならここで進める。
        // 初めに確保するのは、Max Particles と 100000 個の小さい方まで。残りは、粒が増えたときに確保する。
        // emits が偽なら、Prewarm をせず、StopEmitting を呼んだ状態で始める。
        void Start(const ParticleSystem& system, uint32_t seed, const ParticleStep& step, bool emits = true);
        void Advance(const ParticleSystem& system, const ParticleStep& step);
        // 今の時刻で、年齢 0 の粒を出す。step の秒数は使わない。
        void Emit(const ParticleSystem& system, uint32_t count, const ParticleStep& step);
        // 要求 1 件の粒を出す。step の行列は、粒の空間での、出す位置と向き。step の秒数は、1 フレームの全部。
        void SpawnFromParent(const ParticleSystem& system, const ParticleStep& step, const ParticleSubSpawn& spawn);
        // 時刻を 0 に戻し、また出し始める。粒は残す。
        void Restart();
        void StopEmitting();
        // 止めた時刻の続きから、また出し始める。Looping がオフで出し終わっていれば、何もしない。
        void ResumeEmitting();
        void Clear();
        // 粒を、渡したものに全部置き換える。並びは渡した順。Max Particles を超えても全部入る。
        // age が負なら 0 にする。age が lifetime 以上の粒は入れない。
        // ただし、lifetime が 0 の粒は、age を 0 にして入れる。有限でない値の粒も入る。
        // values は、この配列を指さないこと。
        void SetParticles(std::span<const Particle> values);
        [[nodiscard]] bool IsEmitting() const noexcept;
        // 古い順。
        [[nodiscard]] std::span<const Particle> GetParticles() const noexcept;

      private:
        // Max Particles に届いていて出せなければ、偽。
        bool Spawn(const ParticleSystem& system, const ParticleStep& step, const ParticleSpawn& spawn,
                   float gravity_progress);
        // Birth の行が変わっていれば、births を、始めていない値に作り直す。
        void SyncBirths(const ParticleStep& step);
        [[nodiscard]] std::span<ParticleEmission> GetBirths(size_t particle_index) noexcept;

        std::vector<Particle> particles;
        // 粒ごとに、Birth の行の数だけ並ぶ。Birth の行が無ければ空。
        std::vector<ParticleEmission> births;
        // births を作ったときの、Birth の行（出す部品と行の番号）。
        std::vector<std::pair<entt::entity, uint32_t>> birth_rows;
        ParticleEmission emission;
        uint32_t system_seed = 0;
        // 次に出す粒の通し番号。粒の種を作るため。
        uint32_t next_index = 0;
    };

    // Prewarm で進める秒数。Prewarm がオフでも、オンのときの長さを返す。
    [[nodiscard]] float GetPrewarmSeconds(const ParticleSystem& system);

    // 寿命の進み。割った値が有限でなければ 0。寿命が 0、無限大、NaN の粒でも、曲線に有限の値を渡すため。
    [[nodiscard]] float GetParticleProgress(float age, float lifetime) noexcept;

    // 寿命の進みで決まる、今の大きさと色（リニア）。描く側と、粒の一覧を読む側が使う。
    [[nodiscard]] float GetParticleSize(const ParticleSystem& system, const Particle& particle);
    [[nodiscard]] Color GetParticleColor(const ParticleSystem& system, const Particle& particle);
    // Texture Sheet Animation のコマの番号。左上が 0 で、右へ進み、次に下の行へ移る。部分がオフなら 0。
    [[nodiscard]] int32_t GetParticleFrame(const ParticleSystem& system, const Particle& particle);
}

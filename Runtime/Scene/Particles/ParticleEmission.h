#pragma once

#include <cstdint>
#include <functional>

#include "Scene/Particles/ParticleSystem.h"

namespace SDEngine::Scene
{
    // 出す粒 1 つ。
    struct ParticleSpawn
    {
        // 出した時刻から、更新の終わりまでの秒数。
        float age = 0.0f;
        // 出した時刻の、Duration の中での進み。0〜1。
        float cycle_progress = 0.0f;
        // 出した時刻の、更新の中での割合。0 が更新の初め、1 が終わり。
        float update_ratio = 1.0f;
    };

    // 偽を返すと、その更新の残りの粒を捨てる。時刻は進む。
    // 渡すラムダは参照を 1 つだけ捕まえる。std::function の中に収まり、ヒープを確保しないため。
    using ParticleSpawnSink = std::function<bool(const ParticleSpawn& spawn)>;

    // 時刻から、出す数と、出した時刻を決める。
    class ParticleEmission
    {
      public:
        // 時刻、出した量、Burst の番号を 0 に戻し、Start Delay を引く。
        void Start(const ParticleSystem& system, uint32_t system_seed);
        // 親の粒 1 つのために出す。時刻は、親の粒の年齢。emission_enabled は見ない。
        // Looping がオンなら、Duration で止まらず、Burst をくり返さず、Rate の曲線を進み 0 で引く。
        // parent_age が 0 なら、時刻 0 の Burst から出す。0
        // より大きければ、その時刻の続きから出し、前の分は出さない。
        void StartForParticle(const ParticleSystem& system, uint32_t seed, float parent_age);
        // StartForParticle を呼んだあとだけ真。
        [[nodiscard]] bool IsForParticle() const noexcept;
        // 並びの最初の Burst が出す数。確率で外れると 0。Time、Cycles、emission_enabled は使わない。
        [[nodiscard]] static uint32_t GetFirstBurstCount(const ParticleSystem& system, uint32_t seed, float progress);
        // moved_distance は、この更新でエンティティが動いた長さ（m）。
        void Advance(const ParticleSystem& system, float delta_seconds, const ParticleSpawnSink& sink,
                     float moved_distance = 0.0f);
        // 時刻、出した量を 0 に戻し、Start で引いた Start Delay をもう一度待つ。
        void Restart();
        void StopEmitting();
        // 止めた時刻の続きから、また出し始める。Looping がオフで出し終わっていれば、何もしない。
        void ResumeEmitting();
        [[nodiscard]] bool IsEmitting() const noexcept;
        // 今の周の進み。Emit で出す粒と、Gravity Modifier が使う。
        [[nodiscard]] float GetCycleProgress(const ParticleSystem& system) const;

      private:
        // 1 回の Advance のあいだ、変わらない値と、捨てているかどうか。
        struct Update
        {
            const ParticleSystem& system;
            const ParticleSpawnSink& sink;
            // 親の粒のための出し方で、Looping がオンなら、無限大。
            float duration = 0.0f;
            // Burst の時刻の上限。いつも有限。
            float burst_duration = 0.0f;
            float rate_ratio = 0.0f;
            float distance_ratio = 0.0f;
            float delta_seconds = 0.0f;
            float moved_distance = 0.0f;
            // 次の区間が始まる時刻の、更新の中での割合。
            float segment_ratio = 0.0f;
            bool is_accepting = true;
        };

        // 周の中の、続いた時間。begin より後、end 以下。
        struct Segment
        {
            float begin = 0.0f;
            float end = 0.0f;
            // 更新の初めから、begin までの秒数。
            float seconds_before = 0.0f;
            // end から、更新の終わりまでの秒数。
            float seconds_after = 0.0f;
            // 周の中の 1 秒が、更新の何秒に当たるか。
            float age_scale = 1.0f;
            // Looping がオフの周の終わり。Rate の粒を、終わりちょうどでは出さない。
            bool is_final = false;
        };

        void EmitSegment(Update& update, const Segment& segment);
        void EmitRate(Update& update, const Segment& segment);
        void EmitDistance(Update& update, const Segment& segment);
        void EmitBurst(Update& update, const Segment& segment, const ParticleBurst& burst);
        [[nodiscard]] static ParticleSpawn MakeSpawn(const Update& update, const Segment& segment, float spawn_time);
        [[nodiscard]] float GetAmount(float at) const;
        // at までに出した量の端数を、new_base_time からの元の量にする。
        void Rebase(float at, float new_base_time);
        void BeginCycle(float previous_end);

        uint32_t system_seed = 0;
        // 周の中の時刻。Looping なら、周が終わると余りから始める。オフなら、Duration で止まる。
        float time = 0.0f;
        // Start で引いた値。Restart で、もう一度待つために残す。
        float start_delay = 0.0f;
        float remaining_delay = 0.0f;
        // 出した量は、base_amount + (時刻 - base_time) × rate。base_amount は 0 以上 1 未満。
        float base_amount = 0.0f;
        float base_time = 0.0f;
        float rate = 0.0f;
        // 動いた距離で出す量の、まだ出していない端数。0 以上 1 未満。
        float distance_fraction = 0.0f;
        // Burst を出す機会の通し番号。確率と数の割合を引くため。
        uint32_t burst_index = 0;
        // 更新の通し番号。Rate over Time と Rate over Distance の割合を引くため。Start だけで 0 に戻す。
        uint32_t rate_index = 0;
        // 周の始めの 0 秒を、まだ通っていない。
        bool is_cycle_start = true;
        bool is_emitting = false;
        bool is_for_particle = false;
        // Looping がオフで、Duration に届いた。
        bool has_finished = false;
    };
}

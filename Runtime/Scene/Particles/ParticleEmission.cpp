#include "pch.h"
#include "Scene/Particles/ParticleEmission.h"

#include "Core/MinMaxCurve.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleRandom.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 大きすぎる数を、整数へ変換できる範囲に収める。
        [[nodiscard]] uint32_t ToCount(float value)
        {
            constexpr float MAX_COUNT = 4294967040.0f;
            return static_cast<uint32_t>(std::clamp(value, 0.0f, MAX_COUNT));
        }

        // 確率で外れると 0。
        [[nodiscard]] uint32_t GetBurstCount(const ParticleBurst& burst, uint32_t seed, float progress)
        {
            const float probability = LimitParticleValue(burst.probability, PARTICLE_BURST_PROBABILITY);
            if (GetParticleRatio(seed, ParticleRandomItem::BurstProbability) >= probability)
            {
                return 0;
            }
            const float value =
                EvaluateMinMaxCurve(burst.count, progress, GetParticleRatio(seed, ParticleRandomItem::BurstCount));
            return ToCount(std::round(LimitParticleValue(value, PARTICLE_BURST_COUNT)));
        }
    }

    void ParticleEmission::Start(const ParticleSystem& system, uint32_t seed)
    {
        *this = {};
        this->system_seed = seed;
        const float ratio = GetParticleRatio(MakeParticleSeed(seed, 0), ParticleRandomItem::StartDelay);
        this->start_delay =
            LimitParticleValue(EvaluateMinMaxCurve(system.start_delay, 0.0f, ratio), PARTICLE_START_DELAY);
        this->Restart();
    }

    void ParticleEmission::StartForParticle(const ParticleSystem& system, uint32_t seed, float parent_age)
    {
        this->Start(system, seed);
        this->is_for_particle = true;
        if (!(parent_age > 0.0f))
        {
            return;
        }
        const float elapsed = parent_age - this->start_delay;
        if (elapsed < 0.0f)
        {
            this->remaining_delay = -elapsed;
            return;
        }
        this->remaining_delay = 0.0f;
        this->time = elapsed;
        this->is_cycle_start = false;
        // 今の Rate で、時刻 0 から出していたときの端数にする。割合は、次の Advance と同じ番号で引く。
        const float progress =
            system.looping ? 0.0f : std::min(elapsed / LimitParticleValue(system.duration, PARTICLE_DURATION), 1.0f);
        this->rate = LimitParticleValue(
            EvaluateMinMaxCurve(system.rate_over_time, progress,
                                GetParticleRatio(MakeParticleSeed(seed, 0), ParticleRandomItem::RateOverTime)),
            PARTICLE_RATE_OVER_TIME);
        this->Rebase(elapsed, elapsed);
    }

    bool ParticleEmission::IsForParticle() const noexcept
    {
        return this->is_for_particle;
    }

    uint32_t ParticleEmission::GetFirstBurstCount(const ParticleSystem& system, uint32_t seed, float progress)
    {
        return system.bursts.empty() ? 0 : GetBurstCount(system.bursts.front(), seed, progress);
    }

    void ParticleEmission::Restart()
    {
        this->time = 0.0f;
        this->remaining_delay = this->start_delay;
        this->base_amount = 0.0f;
        this->base_time = 0.0f;
        this->distance_fraction = 0.0f;
        this->is_cycle_start = true;
        this->is_emitting = true;
        this->has_finished = false;
    }

    void ParticleEmission::StopEmitting()
    {
        this->is_emitting = false;
    }

    void ParticleEmission::ResumeEmitting()
    {
        this->is_emitting = !this->has_finished;
    }

    bool ParticleEmission::IsEmitting() const noexcept
    {
        return this->is_emitting;
    }

    float ParticleEmission::GetCycleProgress(const ParticleSystem& system) const
    {
        return std::min(this->time / LimitParticleValue(system.duration, PARTICLE_DURATION), 1.0f);
    }

    void ParticleEmission::Advance(const ParticleSystem& system, float delta_seconds, const ParticleSpawnSink& sink,
                                   float moved_distance)
    {
        if (!this->is_emitting)
        {
            return;
        }
        const float cycle_seconds = LimitParticleValue(system.duration, PARTICLE_DURATION);
        // 無限大なら、周が終わらず、曲線を引く進みが 0 になる。
        const float duration =
            this->is_for_particle && system.looping ? std::numeric_limits<float>::infinity() : cycle_seconds;
        const uint32_t rate_seed = MakeParticleSeed(this->system_seed, this->rate_index++);
        Update update{.system = system,
                      .sink = sink,
                      .duration = duration,
                      .burst_duration = cycle_seconds,
                      .rate_ratio = GetParticleRatio(rate_seed, ParticleRandomItem::RateOverTime),
                      .distance_ratio = GetParticleRatio(rate_seed, ParticleRandomItem::RateOverDistance),
                      .delta_seconds = delta_seconds,
                      .moved_distance = moved_distance};

        const float waited = std::min(delta_seconds, this->remaining_delay);
        this->remaining_delay -= waited;
        // 待つあいだに動いた距離は、数えない。
        update.segment_ratio = delta_seconds > 0.0f ? waited / delta_seconds : 0.0f;
        if (this->remaining_delay > 0.0f)
        {
            return;
        }
        float remaining = delta_seconds - waited;

        // 再生中に Duration を短くすると、時刻が新しい Duration を超えている。
        // 間の周のぶんは出さず、余りの時刻までの 1 周だけを、この更新の秒数に縮めて出す。
        if (this->time > duration)
        {
            if (!system.looping)
            {
                this->time = duration;
                this->is_emitting = false;
                this->has_finished = true;
                return;
            }
            const float end = std::fmod(this->time + remaining - duration, duration);
            this->BeginCycle(this->time);
            // 余りが 0 だと、縮める幅が無い。その粒は年齢 0 なので、更新の終わりに出たことにする。
            this->EmitSegment(update, {.end = end,
                                       .seconds_before = end > 0.0f ? waited : delta_seconds,
                                       .age_scale = end > 0.0f ? remaining / end : 0.0f});
            this->time = end;
            return;
        }

        float seconds_before = waited;
        while (this->time + remaining >= duration)
        {
            const float seconds_after = this->time + remaining - duration;
            this->EmitSegment(update, {.begin = this->time,
                                       .end = duration,
                                       .seconds_before = seconds_before,
                                       .seconds_after = seconds_after,
                                       .is_final = !system.looping});
            if (!system.looping)
            {
                this->time = duration;
                this->is_emitting = false;
                this->has_finished = true;
                return;
            }
            seconds_before += duration - this->time;
            this->BeginCycle(duration);
            remaining = seconds_after;
        }
        const float end = this->time + remaining;
        this->EmitSegment(update, {.begin = this->time, .end = end, .seconds_before = seconds_before});
        this->time = end;
    }

    void ParticleEmission::BeginCycle(float previous_end)
    {
        this->Rebase(previous_end, 0.0f);
        this->time = 0.0f;
        this->is_cycle_start = true;
    }

    float ParticleEmission::GetAmount(float at) const
    {
        // 無限大になると、端数が NaN になる。
        return std::min(this->base_amount + (at - this->base_time) * this->rate, std::numeric_limits<float>::max());
    }

    void ParticleEmission::Rebase(float at, float new_base_time)
    {
        const float amount = this->GetAmount(at);
        this->base_amount = amount - std::floor(amount);
        this->base_time = new_base_time;
    }

    ParticleSpawn ParticleEmission::MakeSpawn(const Update& update, const Segment& segment, float spawn_time)
    {
        const float age = segment.seconds_after + (segment.end - spawn_time) * segment.age_scale;
        const float elapsed = segment.seconds_before + (spawn_time - segment.begin) * segment.age_scale;
        return {.age = age,
                .cycle_progress = spawn_time / update.duration,
                .update_ratio =
                    update.delta_seconds > 0.0f ? std::clamp(elapsed / update.delta_seconds, 0.0f, 1.0f) : 1.0f};
    }

    void ParticleEmission::EmitSegment(Update& update, const Segment& segment)
    {
        this->EmitRate(update, segment);
        this->EmitDistance(update, segment);
        if (update.system.emission_enabled || this->is_for_particle)
        {
            for (const ParticleBurst& burst : update.system.bursts)
            {
                this->EmitBurst(update, segment, burst);
            }
        }
        this->is_cycle_start = false;
    }

    void ParticleEmission::EmitRate(Update& update, const Segment& segment)
    {
        float new_rate = 0.0f;
        if (update.system.emission_enabled || this->is_for_particle)
        {
            // 真ん中で引くと、直線の曲線では、出した量が積分と一致する。
            const float middle = segment.begin + (segment.end - segment.begin) * 0.5f;
            new_rate = LimitParticleValue(
                EvaluateMinMaxCurve(update.system.rate_over_time, middle / update.duration, update.rate_ratio),
                PARTICLE_RATE_OVER_TIME);
        }
        if (new_rate != this->rate)
        {
            this->Rebase(segment.begin, segment.begin);
            this->rate = new_rate;
        }

        const float first = std::floor(this->GetAmount(segment.begin));
        const float end_amount = this->GetAmount(segment.end);
        const float last = segment.is_final ? std::ceil(end_amount) - 1.0f : std::floor(end_amount);
        const uint32_t count = ToCount(last - first);
        for (uint32_t i = 0; i < count && update.is_accepting; ++i)
        {
            const float number = first + static_cast<float>(i) + 1.0f;
            const float spawn_time =
                std::clamp(this->base_time + (number - this->base_amount) / this->rate, segment.begin, segment.end);
            update.is_accepting = update.sink(MakeSpawn(update, segment, spawn_time));
        }
    }

    void ParticleEmission::EmitDistance(Update& update, const Segment& segment)
    {
        // 区間の終わりの割合は、年齢から求める。区間の長さを足していくと、誤差で、最後が 1 にならない。
        // 秒数が 0 の更新では、最初の区間が、動いた距離を全部受け持つ。
        const float begin_ratio = update.segment_ratio;
        const float end_ratio = update.delta_seconds > 0.0f
                                    ? std::clamp(1.0f - segment.seconds_after / update.delta_seconds, begin_ratio, 1.0f)
                                    : 1.0f;
        update.segment_ratio = end_ratio;
        if (!update.system.emission_enabled && !this->is_for_particle)
        {
            return;
        }

        const float middle = segment.begin + (segment.end - segment.begin) * 0.5f;
        const float distance_rate = LimitParticleValue(
            EvaluateMinMaxCurve(update.system.rate_over_distance, middle / update.duration, update.distance_ratio),
            PARTICLE_RATE_OVER_DISTANCE);
        const float added = update.moved_distance * (end_ratio - begin_ratio) * distance_rate;
        // NaN もここで外す。
        if (!(added > 0.0f))
        {
            return;
        }
        // 無限大になると、端数が NaN になる。
        const float amount = std::min(this->distance_fraction + added, std::numeric_limits<float>::max());
        const float whole = std::floor(amount);
        const float fraction = this->distance_fraction;
        this->distance_fraction = amount - whole;
        const uint32_t count = ToCount(whole);
        for (uint32_t i = 0; i < count && update.is_accepting; ++i)
        {
            const float local = std::clamp((static_cast<float>(i) + 1.0f - fraction) / added, 0.0f, 1.0f);
            const float ratio = begin_ratio + (end_ratio - begin_ratio) * local;
            const float spawn_time = segment.begin + (segment.end - segment.begin) * local;
            update.is_accepting = update.sink({.age = (1.0f - ratio) * update.delta_seconds,
                                               .cycle_progress = spawn_time / update.duration,
                                               .update_ratio = ratio});
        }
    }

    void ParticleEmission::EmitBurst(Update& update, const Segment& segment, const ParticleBurst& burst)
    {
        if (segment.begin > update.burst_duration)
        {
            return;
        }
        const float first_time = LimitParticleValue(burst.time, PARTICLE_BURST_TIME);
        const float interval = LimitParticleValue(burst.interval, PARTICLE_BURST_INTERVAL);
        const int32_t cycles = LimitParticleCount(burst.cycles);

        // 過ぎた番号は飛ばす。丸めの誤差で飛ばしすぎないように、1 つ前から見る。
        const float passed = std::floor((segment.begin - first_time) / interval) - 1.0f;
        for (auto number = static_cast<int64_t>(std::max(passed, 0.0f)); cycles == 0 || number < cycles; ++number)
        {
            const float burst_time = first_time + interval * static_cast<float>(number);
            // くり返しは、周の終わりでは出さない。次の周の 0 秒と重なるため。
            if (burst_time > std::min(segment.end, update.burst_duration) ||
                (number > 0 && burst_time >= update.burst_duration))
            {
                return;
            }
            if (burst_time <= segment.begin && !this->is_cycle_start)
            {
                continue;
            }
            const uint32_t seed = MakeParticleSeed(this->system_seed, this->burst_index++);
            const ParticleSpawn spawn = MakeSpawn(update, segment, burst_time);
            const uint32_t count = GetBurstCount(burst, seed, spawn.cycle_progress);
            for (uint32_t i = 0; i < count && update.is_accepting; ++i)
            {
                update.is_accepting = update.sink(spawn);
            }
        }
    }
}

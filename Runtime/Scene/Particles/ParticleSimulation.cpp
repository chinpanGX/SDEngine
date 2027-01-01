#include "pch.h"
#include "Scene/Particles/ParticleSimulation.h"

#include "Core/MinMaxCurve.h"
#include "Core/SrgbConversion.h"
#include "Scene/Particles/ParticleCollision.h"
#include "Scene/Particles/ParticleEvaluate.h"
#include "Scene/Particles/ParticleForces.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleNoise.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleShape.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr double PREWARM_STEP_SECONDS = 0.02;

        // 年齢を増やしたあとに呼ぶ。速度を先に変え、そのあと位置を変える。
        void Move(const ParticleSystem& system, const ParticleStep& step, uint32_t system_seed, float gravity_progress,
                  float seconds, Particle& particle)
        {
            const float fall = EvaluateParticleCurve(system.gravity_modifier, gravity_progress, particle.seed,
                                                     ParticleRandomItem::GravityModifier, PARTICLE_GRAVITY_MODIFIER) *
                               seconds;
            particle.velocity.x += step.gravity.x * fall;
            particle.velocity.y += step.gravity.y * fall;
            particle.velocity.z += step.gravity.z * fall;
            Vector3 total = particle.velocity;
            particle.added_velocity = {};
            if (system.velocity_over_lifetime_enabled || system.force_over_lifetime_enabled ||
                system.limit_velocity_over_lifetime_enabled || system.noise_enabled)
            {
                const float progress = GetParticleProgress(std::max(particle.age - seconds, 0.0f), particle.lifetime);
                const Vector3 force = GetForceOverLifetime(system, step, particle, progress);
                const Vector3 velocity = GetVelocityOverLifetime(system, step, particle, progress);
                const Vector3 noise = GetNoiseVelocity(system, system_seed, particle, progress);
                const Vector3 added{velocity.x + noise.x, velocity.y + noise.y, velocity.z + noise.z};
                total = LimitParticleVelocity(system, particle, progress, seconds,
                                              {particle.velocity.x + force.x * seconds + added.x,
                                               particle.velocity.y + force.y * seconds + added.y,
                                               particle.velocity.z + force.z * seconds + added.z});
                particle.velocity = {total.x - added.x, total.y - added.y, total.z - added.z};
                particle.added_velocity = added;
            }
            if (step.collider != nullptr)
            {
                MoveWithCollision(system, *step.collider, total, seconds, particle);
            }
            else
            {
                particle.position.x += total.x * seconds;
                particle.position.y += total.y * seconds;
                particle.position.z += total.z * seconds;
            }
            if (system.rotation_over_lifetime_enabled)
            {
                particle.rotation +=
                    EvaluateParticleCurve(system.rotation_over_lifetime,
                                          GetParticleProgress(particle.age, particle.lifetime), particle.seed,
                                          ParticleRandomItem::RotationOverLifetime, PARTICLE_ROTATION_OVER_LIFETIME) *
                    seconds;
            }
        }

        [[nodiscard]] float MultiplyInSrgb(float a, float b)
        {
            return SrgbToLinear(LinearToSrgb(a) * LinearToSrgb(b));
        }

        [[nodiscard]] size_t GetMaxParticles(const ParticleSystem& system)
        {
            return static_cast<size_t>(LimitParticleCount(system.max_particles));
        }

        // 先に確保する数には上限を置く。極端に大きい Max Particles で、確保に失敗して落ちるのを防ぐため。
        // 超えた分は、粒が増えたときに配列が伸びる。
        [[nodiscard]] size_t GetReserveCount(const ParticleSystem& system)
        {
            constexpr size_t MAX_RESERVE_COUNT = 100000;
            return std::min(GetMaxParticles(system), MAX_RESERVE_COUNT);
        }
    }

    Matrix4x4 InterpolateEmitter(const Matrix4x4& previous, const Matrix4x4& current, float ratio)
    {
        if (ratio <= 0.0f || previous == current)
        {
            return previous;
        }
        if (ratio >= 1.0f)
        {
            return current;
        }
        // 要素ごとに混ぜると、回転の途中で軸が縮む。
        const auto to_rotation = [](const Matrix4x4& matrix) {
            DirectX::XMFLOAT4X4 stored;
            std::memcpy(&stored, matrix.m, sizeof(stored));
            return DirectX::XMQuaternionRotationMatrix(DirectX::XMLoadFloat4x4(&stored));
        };
        DirectX::XMFLOAT4X4 stored;
        DirectX::XMStoreFloat4x4(&stored, DirectX::XMMatrixRotationQuaternion(DirectX::XMQuaternionSlerp(
                                              to_rotation(previous), to_rotation(current), ratio)));
        Matrix4x4 result;
        std::memcpy(result.m, &stored, sizeof(stored));
        for (uint32_t axis = 0; axis < 3; ++axis)
        {
            result.m[3][axis] = previous.m[3][axis] + (current.m[3][axis] - previous.m[3][axis]) * ratio;
        }
        return result;
    }

    void ParticleSimulation::Start(const ParticleSystem& system, uint32_t seed, const ParticleStep& step)
    {
        this->particles.clear();
        this->particles.reserve(GetReserveCount(system));
        this->system_seed = seed;
        this->next_index = 0;
        this->emission.Start(system, seed);
        if (!system.prewarm)
        {
            return;
        }

        // 回数は整数で数える。float で足した時刻と長さを比べると、誤差で 1 回ずれるため。
        const double seconds = GetPrewarmSeconds(system);
        const auto count = static_cast<int64_t>(std::floor(seconds / PREWARM_STEP_SECONDS + 0.001));
        // 先に進めるあいだ、エンティティは動かない。
        ParticleStep prewarm_step = step;
        prewarm_step.previous_emitter = step.emitter;
        prewarm_step.moved_distance = 0.0f;
        prewarm_step.delta_seconds = static_cast<float>(PREWARM_STEP_SECONDS);
        for (int64_t i = 0; i < count; ++i)
        {
            this->Advance(system, prewarm_step);
        }
        const double rest = seconds - static_cast<double>(count) * PREWARM_STEP_SECONDS;
        if (rest > 0.0001)
        {
            prewarm_step.delta_seconds = static_cast<float>(rest);
            this->Advance(system, prewarm_step);
        }
    }

    void ParticleSimulation::Advance(const ParticleSystem& system, const ParticleStep& step)
    {
        this->particles.reserve(GetReserveCount(system));
        const float gravity_progress = this->emission.GetCycleProgress(system);

        // 残る粒を前に詰める。古い順を保つため、終わりの粒との入れ替えはしない。
        size_t kept = 0;
        for (Particle& particle : this->particles)
        {
            particle.age += step.delta_seconds;
            if (particle.age >= particle.lifetime)
            {
                continue;
            }
            Move(system, step, this->system_seed, gravity_progress, step.delta_seconds, particle);
            this->particles[kept++] = particle;
        }
        this->particles.resize(kept);

        const auto spawn = [&](const ParticleSpawn& value) {
            return this->Spawn(system, step, value, gravity_progress);
        };
        this->emission.Advance(
            system, step.delta_seconds, [&spawn](const ParticleSpawn& value) { return spawn(value); },
            step.moved_distance);
    }

    void ParticleSimulation::Emit(const ParticleSystem& system, uint32_t count, const ParticleStep& step)
    {
        this->particles.reserve(GetReserveCount(system));
        const float progress = this->emission.GetCycleProgress(system);
        for (uint32_t i = 0; i < count; ++i)
        {
            if (!this->Spawn(system, step, {.cycle_progress = progress}, progress))
            {
                return;
            }
        }
    }

    bool ParticleSimulation::Spawn(const ParticleSystem& system, const ParticleStep& step, const ParticleSpawn& spawn,
                                   float gravity_progress)
    {
        if (this->particles.size() >= GetMaxParticles(system))
        {
            return false;
        }
        const uint32_t seed = MakeParticleSeed(this->system_seed, this->next_index++);
        const float progress = spawn.cycle_progress;
        const float lifetime = EvaluateParticleCurve(system.start_lifetime, progress, seed,
                                                     ParticleRandomItem::StartLifetime, PARTICLE_START_LIFETIME);
        if (spawn.age >= lifetime)
        {
            return true;
        }

        // 粒ごとに作るのは、形を変えても、大きさや寿命の乱数が変わらないようにするため。
        ParticleRandom shape_random(seed, ParticleRandomItem::Shape);
        const ParticleShapeSample shape = SampleParticleShape(system, shape_random);
        const float speed = EvaluateParticleCurve(system.start_speed, progress, seed, ParticleRandomItem::StartSpeed,
                                                  PARTICLE_START_SPEED);
        // 速度に、エンティティの移動を足さない。
        const Matrix4x4 emitter = InterpolateEmitter(step.previous_emitter, step.emitter, spawn.update_ratio);
        Matrix4x4 rotation = emitter;
        rotation.m[3][0] = 0.0f;
        rotation.m[3][1] = 0.0f;
        rotation.m[3][2] = 0.0f;

        Particle particle{.position = ToVector3(TransformPoint({shape.position.x * step.position_scale.x,
                                                                shape.position.y * step.position_scale.y,
                                                                shape.position.z * step.position_scale.z},
                                                               emitter)),
                          .velocity = ToVector3(TransformPoint({shape.direction.x * speed * step.velocity_scale.x,
                                                                shape.direction.y * speed * step.velocity_scale.y,
                                                                shape.direction.z * speed * step.velocity_scale.z},
                                                               rotation)),
                          .age = spawn.age,
                          .lifetime = lifetime,
                          .start_size = EvaluateParticleCurve(system.start_size, progress, seed,
                                                              ParticleRandomItem::StartSize, PARTICLE_START_SIZE),
                          .rotation = EvaluateParticleCurve(system.start_rotation, progress, seed,
                                                            ParticleRandomItem::StartRotation, PARTICLE_START_ROTATION),
                          .start_color = EvaluateMinMaxGradient(system.start_color, progress,
                                                                GetParticleRatio(seed, ParticleRandomItem::StartColor)),
                          .seed = seed};
        Move(system, step, this->system_seed, gravity_progress, spawn.age, particle);
        this->particles.push_back(particle);
        return true;
    }

    void ParticleSimulation::Restart()
    {
        this->emission.Restart();
    }

    void ParticleSimulation::StopEmitting()
    {
        this->emission.StopEmitting();
    }

    void ParticleSimulation::ResumeEmitting()
    {
        this->emission.ResumeEmitting();
    }

    void ParticleSimulation::Clear()
    {
        this->particles.clear();
    }

    void ParticleSimulation::SetParticles(std::span<const Particle> values)
    {
        // 容量は残す。毎フレーム呼ばれても、確保し直さないため。
        this->particles.clear();
        for (Particle particle : values)
        {
            // 負の無限大も、ここで 0 になる。
            if (particle.age < 0.0f)
            {
                particle.age = 0.0f;
            }
            if (particle.lifetime == 0.0f)
            {
                // 次の更新で消える。それまでは描く。
                particle.age = 0.0f;
            }
            else if (particle.lifetime == std::numeric_limits<float>::infinity())
            {
                // 消えない粒。年齢が決まらないと描けないので、0 から数え直す。
                if (!std::isfinite(particle.age))
                {
                    particle.age = 0.0f;
                }
            }
            else if (particle.age >= particle.lifetime)
            {
                // NaN との比べは偽になるので、age か lifetime が NaN の粒は残る。
                continue;
            }
            this->particles.push_back(particle);
        }
    }

    bool ParticleSimulation::IsEmitting() const noexcept
    {
        return this->emission.IsEmitting();
    }

    std::span<const Particle> ParticleSimulation::GetParticles() const noexcept
    {
        return this->particles;
    }

    float GetPrewarmSeconds(const ParticleSystem& system)
    {
        // 割合で混ぜた値は、割合 0 と 1 の間に入る。点の間の曲線は、傾きによって点の値を超えるので、細かく見る。
        double longest = 0.0;
        const auto sample = [&system, &longest](float progress) {
            for (const float ratio : {0.0f, 1.0f})
            {
                const float lifetime = LimitParticleValue(EvaluateMinMaxCurve(system.start_lifetime, progress, ratio),
                                                          PARTICLE_START_LIFETIME);
                longest = std::max(longest, static_cast<double>(lifetime));
            }
        };
        constexpr int SAMPLE_COUNT = 256;
        for (int i = 0; i <= SAMPLE_COUNT; ++i)
        {
            sample(static_cast<float>(i) / static_cast<float>(SAMPLE_COUNT));
        }
        for (const Curve* curve : {&system.start_lifetime.max_curve, &system.start_lifetime.min_curve})
        {
            for (const CurveKey& key : curve->keys)
            {
                if (key.time >= 0.0f && key.time <= 1.0f)
                {
                    sample(key.time);
                }
            }
        }

        const double duration = LimitParticleValue(system.duration, PARTICLE_DURATION);
        // 引く数は、割り切れる組で、float の誤差のために 1 周増えないようにする分。
        const double cycles = std::max(1.0, std::ceil(longest / duration - 0.001));
        return static_cast<float>(cycles * duration);
    }

    float GetParticleProgress(float age, float lifetime) noexcept
    {
        const float progress = age / lifetime;
        return std::isfinite(progress) ? progress : 0.0f;
    }

    float GetParticleSize(const ParticleSystem& system, const Particle& particle)
    {
        if (!system.size_over_lifetime_enabled)
        {
            return particle.start_size;
        }
        return particle.start_size *
               EvaluateParticleCurve(system.size_over_lifetime, GetParticleProgress(particle.age, particle.lifetime),
                                     particle.seed, ParticleRandomItem::SizeOverLifetime, PARTICLE_SIZE_OVER_LIFETIME);
    }

    Color GetParticleColor(const ParticleSystem& system, const Particle& particle)
    {
        if (!system.color_over_lifetime_enabled)
        {
            return particle.start_color;
        }
        const Color color =
            EvaluateMinMaxGradient(system.color_over_lifetime, GetParticleProgress(particle.age, particle.lifetime),
                                   GetParticleRatio(particle.seed, ParticleRandomItem::ColorOverLifetime));
        return {MultiplyInSrgb(particle.start_color.r, color.r), MultiplyInSrgb(particle.start_color.g, color.g),
                MultiplyInSrgb(particle.start_color.b, color.b), particle.start_color.a * color.a};
    }

    int32_t GetParticleFrame(const ParticleSystem& system, const Particle& particle)
    {
        if (!system.texture_sheet_animation_enabled)
        {
            return 0;
        }
        // double で計算する。回数が大きいと、コマの番号が int32_t に収まらないため。
        const double count = static_cast<double>(LimitTextureSheetTiles(system.texture_sheet_tiles_x)) *
                             static_cast<double>(LimitTextureSheetTiles(system.texture_sheet_tiles_y));
        const double curve = EvaluateParticleCurve(
            system.texture_sheet_frame_over_time, GetParticleProgress(particle.age, particle.lifetime), particle.seed,
            ParticleRandomItem::TextureSheetFrame, PARTICLE_TEXTURE_SHEET_FRAME_OVER_TIME);
        // 始めのコマは、粒が出たときの値で決まる。
        const double start =
            EvaluateParticleCurve(system.texture_sheet_start_frame, 0.0f, particle.seed,
                                  ParticleRandomItem::TextureSheetStartFrame, PARTICLE_TEXTURE_SHEET_START_FRAME);
        const double cycles = LimitParticleCount(system.texture_sheet_cycles);
        return static_cast<int32_t>(std::fmod(std::floor(start * count + curve * cycles * count), count));
    }
}

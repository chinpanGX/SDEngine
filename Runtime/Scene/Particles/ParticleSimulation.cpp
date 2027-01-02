#include "pch.h"
#include "Scene/Particles/ParticleSimulation.h"

#include <bit>

#include "Core/MinMaxCurve.h"
#include "Core/SrgbConversion.h"
#include "Scene/Particles/ParticleCollision.h"
#include "Scene/Particles/ParticleEvaluate.h"
#include "Scene/Particles/ParticleForces.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleNoise.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleShape.h"
#include "Scene/Particles/ParticleSubEmission.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr double PREWARM_STEP_SECONDS = 0.02;

        // 年齢を増やしたあとに呼ぶ。速度を先に変え、そのあと位置を変える。当たったら真を返す。
        bool Move(const ParticleSystem& system, const ParticleStep& step, uint32_t system_seed, float gravity_progress,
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
            bool has_hit = false;
            if (step.collider != nullptr)
            {
                has_hit = MoveWithCollision(system, *step.collider, total, seconds, particle);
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
            return has_hit;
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

        // 年齢 0 の粒。emitter は、粒の空間での、出す位置と向き。
        [[nodiscard]] Particle MakeParticle(const ParticleSystem& system, const ParticleStep& step,
                                            const Matrix4x4& emitter, uint32_t seed, float progress, float lifetime)
        {
            // 粒ごとに作るのは、形を変えても、大きさや寿命の乱数が変わらないようにするため。
            ParticleRandom shape_random(seed, ParticleRandomItem::Shape);
            const ParticleShapeSample shape = SampleParticleShape(system, shape_random);
            const float speed = EvaluateParticleCurve(system.start_speed, progress, seed,
                                                      ParticleRandomItem::StartSpeed, PARTICLE_START_SPEED);
            return {.position = ToVector3(TransformPoint({shape.position.x * step.position_scale.x,
                                                          shape.position.y * step.position_scale.y,
                                                          shape.position.z * step.position_scale.z},
                                                         emitter)),
                    .velocity = ToVector3(TransformPoint({shape.direction.x * speed * step.velocity_scale.x,
                                                          shape.direction.y * speed * step.velocity_scale.y,
                                                          shape.direction.z * speed * step.velocity_scale.z},
                                                         RemoveTranslation(emitter))),
                    .lifetime = lifetime,
                    .start_size = EvaluateParticleCurve(system.start_size, progress, seed,
                                                        ParticleRandomItem::StartSize, PARTICLE_START_SIZE),
                    .rotation = EvaluateParticleCurve(system.start_rotation, progress, seed,
                                                      ParticleRandomItem::StartRotation, PARTICLE_START_ROTATION),
                    .start_color = EvaluateMinMaxGradient(system.start_color, progress,
                                                          GetParticleRatio(seed, ParticleRandomItem::StartColor)),
                    .seed = seed,
                    .rotation_axis = GetParticleRotationAxis(system, shape.direction, seed)};
        }

        // 粒 1 つを動かす範囲。
        struct MoveRange
        {
            float seconds = 0.0f;
            float start_age = 0.0f;
            // 動き始める時刻の、刻みの中での割合。
            float step_ratio = 0.0f;
            bool is_dying = false;
        };

        // 要求を作るときの、親の粒の値。位置と速度は世界の座標。
        struct SubSource
        {
            const ParticleSystem& system;
            const ParticleSubOutput& output;
            const Particle& particle;
            const MoveRange& range;
            Vector3 begin;
            Vector3 end;
            Vector3 velocity;
            float frame_begin = 0.0f;
        };

        [[nodiscard]] bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        // 寿命の来た粒は、Birth と Death の行だけが使う。
        [[nodiscard]] bool MovesDyingParticles(const ParticleStep& step)
        {
            return step.sub_output != nullptr &&
                   std::ranges::any_of(step.sub_output->targets, [](const ParticleSubTarget& target) {
                       return target.settings->type != ParticleSubEmitterType::Collision;
                   });
        }

        [[nodiscard]] Vector3 ToWorld(const Vector3& value, const Vector3& scale, const Matrix4x4& matrix)
        {
            return ToVector3(TransformPoint({value.x * scale.x, value.y * scale.y, value.z * scale.z}, matrix));
        }

        // 上限に届いていれば、捨てて偽を返す。
        bool AddSubSpawn(const ParticleSubOutput& output, const ParticleSubSpawn& spawn)
        {
            if (output.spawns->size() >= MAX_PARTICLE_SUB_SPAWNS)
            {
                *output.is_full = true;
                return false;
            }
            output.spawns->push_back(spawn);
            return true;
        }

        // age は、引き継ぐ値を引く年齢。
        [[nodiscard]] ParticleSubSpawn MakeSubSpawn(const SubSource& source, const ParticleSubTarget& target, float age)
        {
            const ParticleSubEmitter& settings = *target.settings;
            ParticleSubSpawn spawn{.target = target.target,
                                   .position = source.end,
                                   .velocity = source.velocity,
                                   .remaining_ratio = 1.0f - source.output.frame_end,
                                   .progress = GetParticleProgress(age, source.particle.lifetime)};
            if (settings.inherit_color || settings.inherit_size)
            {
                Particle particle = source.particle;
                particle.age = age;
                spawn.color = settings.inherit_color ? GetParticleColor(source.system, particle) : spawn.color;
                spawn.size = settings.inherit_size ? GetParticleSize(source.system, particle) : spawn.size;
            }
            spawn.rotation = settings.inherit_rotation ? source.particle.rotation : 0.0f;
            spawn.lifetime = settings.inherit_lifetime ? std::max(source.particle.lifetime - age, 0.0f) : 1.0f;
            return spawn;
        }

        void EmitBirth(const SubSource& source, const ParticleSubTarget& target, uint32_t seed,
                       ParticleEmission& emission)
        {
            const MoveRange& range = source.range;
            const float lifetime = source.particle.lifetime;
            // 消えない粒では、刻みの全部。NaN との比べは偽になる。
            const float left = lifetime - range.start_age;
            const float alive = left < range.seconds ? std::max(left, 0.0f) : range.seconds;
            const float alive_ratio = range.seconds > 0.0f ? alive / range.seconds : 1.0f;
            if (!emission.IsForParticle())
            {
                emission.StartForParticle(*target.system, seed, range.start_age);
            }

            struct Sink
            {
                const SubSource& source;
                const ParticleSubTarget& target;
                float alive;
                float alive_ratio;
                // 直前の要求の時刻。同じ時刻の粒を、1 件にまとめるため。
                float last_ratio = -1.0f;
            } context{.source = source, .target = target, .alive = alive, .alive_ratio = alive_ratio};
            const float distance =
                Length({source.end.x - source.begin.x, source.end.y - source.begin.y, source.end.z - source.begin.z}) *
                alive_ratio;
            emission.Advance(
                *target.system, alive,
                [&context](const ParticleSpawn& value) {
                    const SubSource& from = context.source;
                    std::vector<ParticleSubSpawn>& spawns = *from.output.spawns;
                    if (value.update_ratio == context.last_ratio)
                    {
                        // 入りきらない数は数えない。極端に大きい Burst で、止まったように見えるのを防ぐ。
                        return ++spawns.back().count < GetMaxParticles(*context.target.system);
                    }
                    const float ratio = value.update_ratio * context.alive_ratio;
                    ParticleSubSpawn spawn = MakeSubSpawn(
                        from, context.target,
                        std::min(from.range.start_age + value.update_ratio * context.alive, from.particle.lifetime));
                    spawn.position = {from.begin.x + (from.end.x - from.begin.x) * ratio,
                                      from.begin.y + (from.end.y - from.begin.y) * ratio,
                                      from.begin.z + (from.end.z - from.begin.z) * ratio};
                    spawn.remaining_ratio += (1.0f - ratio) * (from.output.frame_end - from.frame_begin);
                    context.last_ratio = value.update_ratio;
                    return AddSubSpawn(from.output, spawn);
                },
                distance);
        }

        void EmitFirstBurst(const SubSource& source, const ParticleSubTarget& target, uint32_t seed)
        {
            ParticleSubSpawn spawn =
                MakeSubSpawn(source, target, std::min(source.particle.age, source.particle.lifetime));
            if (source.range.is_dying)
            {
                // 寿命 0 の粒では、割り算で 1 にならない。
                spawn.progress = 1.0f;
            }
            const uint32_t count = ParticleEmission::GetFirstBurstCount(
                *target.system, MakeParticleSeed(seed, std::bit_cast<uint32_t>(source.particle.age)), spawn.progress);
            // 入りきらない数は頼まない。極端に大きい Burst で、止まったように見えるのを防ぐ。
            spawn.count = static_cast<uint32_t>(std::min<size_t>(count, GetMaxParticles(*target.system)));
            if (spawn.count > 0)
            {
                AddSubSpawn(source.output, spawn);
            }
        }

        // 粒を動かし、Sub Emitters の使える行があれば、要求を作る。births は、この粒の、Birth の行の数だけの並び。
        void MoveAndEmit(const ParticleSystem& system, const ParticleStep& step, uint32_t system_seed,
                         float gravity_progress, const MoveRange& range, std::span<ParticleEmission> births,
                         Particle& particle)
        {
            if (step.sub_output == nullptr)
            {
                Move(system, step, system_seed, gravity_progress, range.seconds, particle);
                return;
            }
            const ParticleSubOutput& output = *step.sub_output;
            const Vector3 begin =
                ToWorld(particle.position, output.scale,
                        InterpolateEmitter(output.previous_to_world, output.to_world, range.step_ratio));
            const bool has_hit = Move(system, step, system_seed, gravity_progress, range.seconds, particle);
            const SubSource source{.system = system,
                                   .output = output,
                                   .particle = particle,
                                   .range = range,
                                   .begin = begin,
                                   .end = ToWorld(particle.position, output.scale, output.to_world),
                                   .velocity = ToWorld({particle.velocity.x + particle.added_velocity.x,
                                                        particle.velocity.y + particle.added_velocity.y,
                                                        particle.velocity.z + particle.added_velocity.z},
                                                       output.scale, RemoveTranslation(output.to_world)),
                                   .frame_begin =
                                       output.frame_begin + (output.frame_end - output.frame_begin) * range.step_ratio};
            if (!IsFinite(source.begin) || !IsFinite(source.end) || !IsFinite(source.velocity))
            {
                return;
            }
            size_t birth_index = 0;
            for (const ParticleSubTarget& target : output.targets)
            {
                const ParticleSubEmitterType type = target.settings->type;
                ParticleEmission* const birth =
                    type == ParticleSubEmitterType::Birth ? &births[birth_index++] : nullptr;
                const uint32_t seed = MakeParticleSeed(particle.seed, target.row_index);
                if (GetParticleRatio(seed, ParticleRandomItem::SubEmitterProbability) >=
                    LimitParticleValue(target.settings->emit_probability, PARTICLE_SUB_EMITTER_PROBABILITY))
                {
                    continue;
                }
                if (birth != nullptr)
                {
                    EmitBirth(source, target, seed, *birth);
                }
                else if (type == ParticleSubEmitterType::Collision ? has_hit : range.is_dying)
                {
                    EmitFirstBurst(source, target, seed);
                }
            }
        }
    }

    Matrix4x4 RemoveTranslation(Matrix4x4 matrix)
    {
        matrix.m[3][0] = 0.0f;
        matrix.m[3][1] = 0.0f;
        matrix.m[3][2] = 0.0f;
        return matrix;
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

    void ParticleSimulation::Start(const ParticleSystem& system, uint32_t seed, const ParticleStep& step, bool emits)
    {
        this->Clear();
        this->birth_rows.clear();
        this->particles.reserve(GetReserveCount(system));
        this->system_seed = seed;
        this->next_index = 0;
        this->emission.Start(system, seed);
        if (!emits)
        {
            this->emission.StopEmitting();
            return;
        }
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

    void ParticleSimulation::SyncBirths(const ParticleStep& step)
    {
        const std::span<const ParticleSubTarget> targets =
            step.sub_output != nullptr ? step.sub_output->targets : std::span<const ParticleSubTarget>();
        size_t count = 0;
        bool is_same = true;
        for (const ParticleSubTarget& target : targets)
        {
            if (target.settings->type == ParticleSubEmitterType::Birth)
            {
                is_same = is_same && count < this->birth_rows.size() &&
                          this->birth_rows[count] == std::pair(target.target, target.row_index);
                ++count;
            }
        }
        if (is_same && count == this->birth_rows.size())
        {
            return;
        }
        this->birth_rows.clear();
        for (const ParticleSubTarget& target : targets)
        {
            if (target.settings->type == ParticleSubEmitterType::Birth)
            {
                this->birth_rows.emplace_back(target.target, target.row_index);
            }
        }
        this->births.assign(this->particles.size() * this->birth_rows.size(), ParticleEmission{});
    }

    std::span<ParticleEmission> ParticleSimulation::GetBirths(size_t particle_index) noexcept
    {
        const size_t count = this->birth_rows.size();
        return std::span(this->births).subspan(particle_index * count, count);
    }

    void ParticleSimulation::Advance(const ParticleSystem& system, const ParticleStep& step)
    {
        this->particles.reserve(GetReserveCount(system));
        this->SyncBirths(step);
        const float gravity_progress = this->emission.GetCycleProgress(system);
        const bool moves_dying = MovesDyingParticles(step);

        // 残る粒を前に詰める。古い順を保つため、終わりの粒との入れ替えはしない。
        size_t kept = 0;
        for (size_t index = 0; index < this->particles.size(); ++index)
        {
            Particle& particle = this->particles[index];
            const float start_age = particle.age;
            particle.age += step.delta_seconds;
            const bool is_dying = particle.age >= particle.lifetime;
            if (is_dying && !moves_dying)
            {
                continue;
            }
            const std::span<ParticleEmission> particle_births = this->GetBirths(index);
            MoveAndEmit(system, step, this->system_seed, gravity_progress,
                        {.seconds = step.delta_seconds, .start_age = start_age, .is_dying = is_dying}, particle_births,
                        particle);
            if (is_dying)
            {
                continue;
            }
            if (kept != index)
            {
                this->particles[kept] = particle;
                std::ranges::copy(particle_births, this->GetBirths(kept).begin());
            }
            ++kept;
        }
        this->particles.resize(kept);
        this->births.resize(kept * this->birth_rows.size());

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
        const float lifetime = EvaluateParticleCurve(system.start_lifetime, spawn.cycle_progress, seed,
                                                     ParticleRandomItem::StartLifetime, PARTICLE_START_LIFETIME);
        if (spawn.age >= lifetime)
        {
            return true;
        }

        // 速度に、エンティティの移動を足さない。
        Particle particle =
            MakeParticle(system, step, InterpolateEmitter(step.previous_emitter, step.emitter, spawn.update_ratio),
                         seed, spawn.cycle_progress, lifetime);
        particle.age = spawn.age;
        this->births.resize(this->births.size() + this->birth_rows.size());
        MoveAndEmit(system, step, this->system_seed, gravity_progress,
                    {.seconds = spawn.age, .step_ratio = spawn.update_ratio}, this->GetBirths(this->particles.size()),
                    particle);
        this->particles.push_back(particle);
        return true;
    }

    void ParticleSimulation::SpawnFromParent(const ParticleSystem& system, const ParticleStep& step,
                                             const ParticleSubSpawn& spawn)
    {
        this->particles.reserve(GetReserveCount(system));
        this->SyncBirths(step);
        const float gravity_progress = this->emission.GetCycleProgress(system);
        const bool moves_dying = MovesDyingParticles(step);
        const float age = spawn.remaining_ratio * step.delta_seconds;
        const float step_count = std::clamp(std::ceil(age / MAX_PARTICLE_STEP_SECONDS), 1.0f, MAX_PARTICLE_STEP_COUNT);
        const float frame_width = spawn.remaining_ratio / step_count;
        ParticleStep part = step;
        part.delta_seconds = age / step_count;
        ParticleSubOutput output;
        if (step.sub_output != nullptr)
        {
            output = *step.sub_output;
            part.sub_output = &output;
        }

        for (uint32_t i = 0; i < spawn.count; ++i)
        {
            if (this->particles.size() >= GetMaxParticles(system))
            {
                return;
            }
            const uint32_t seed = MakeParticleSeed(this->system_seed, this->next_index++);
            const float lifetime =
                spawn.lifetime * EvaluateParticleCurve(system.start_lifetime, spawn.progress, seed,
                                                       ParticleRandomItem::StartLifetime, PARTICLE_START_LIFETIME);
            // 残りの寿命を引き継いで 0 になった粒は、1 フレームだけ残す。
            if (age >= lifetime && !(age == 0.0f && lifetime == 0.0f))
            {
                continue;
            }
            Particle particle = MakeParticle(system, step, step.emitter, seed, spawn.progress, lifetime);
            particle.start_color = {MultiplyInSrgb(particle.start_color.r, spawn.color.r),
                                    MultiplyInSrgb(particle.start_color.g, spawn.color.g),
                                    MultiplyInSrgb(particle.start_color.b, spawn.color.b),
                                    particle.start_color.a * spawn.color.a};
            particle.start_size *= spawn.size;
            particle.rotation += spawn.rotation;

            const size_t index = this->particles.size();
            this->births.resize(this->births.size() + this->birth_rows.size());
            bool is_dying = false;
            for (uint32_t number = 0; number < static_cast<uint32_t>(step_count) && !is_dying; ++number)
            {
                // 終わりから数える。初めから足すと、最後の割合が、ちょうど 1 にならない。
                output.frame_begin = 1.0f - frame_width * (step_count - static_cast<float>(number));
                output.frame_end = 1.0f - frame_width * (step_count - static_cast<float>(number) - 1.0f);
                const float start_age = particle.age;
                particle.age += part.delta_seconds;
                // 途中で消えるのは、当たりで寿命が減ったとき。
                is_dying = number > 0 && particle.age >= particle.lifetime;
                if (!is_dying || moves_dying)
                {
                    MoveAndEmit(system, part, this->system_seed, gravity_progress,
                                {.seconds = part.delta_seconds, .start_age = start_age, .is_dying = is_dying},
                                this->GetBirths(index), particle);
                }
            }
            if (is_dying)
            {
                this->births.resize(index * this->birth_rows.size());
                continue;
            }
            this->particles.push_back(particle);
        }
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
        this->births.clear();
    }

    void ParticleSimulation::SetParticles(std::span<const Particle> values)
    {
        // 前の粒と比べながら、同じ配列に書く。容量は残るので、毎フレーム呼ばれても、確保し直さない。
        const size_t previous_count = this->particles.size();
        const size_t birth_count = this->birth_rows.size();
        if (values.size() > previous_count)
        {
            this->particles.resize(values.size());
            this->births.resize(values.size() * birth_count);
        }
        size_t kept = 0;
        for (size_t index = 0; index < values.size(); ++index)
        {
            Particle particle = values[index];
            const bool is_same = index < previous_count && particle.seed == this->particles[index].seed &&
                                 particle.age == this->particles[index].age;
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
            this->particles[kept] = particle;
            for (size_t row = 0; row < birth_count; ++row)
            {
                // 読んだ粒をそのまま書いたときは、出しの続きを保つ。
                this->births[kept * birth_count + row] =
                    is_same ? this->births[index * birth_count + row] : ParticleEmission{};
            }
            ++kept;
        }
        this->particles.resize(kept);
        this->births.resize(kept * birth_count);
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

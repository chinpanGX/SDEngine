#include "pch.h"
#include "Scene/Particles/ParticlePlayback.h"

#include <atomic>
#include <format>
#include <random>

#include "Core/Log.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Particles/ParticleForces.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 1 回に進める秒数の上限。長いフレームでも、粒の動きが短いフレームと同じになるように分ける。
        constexpr float MAX_STEP_SECONDS = 0.03f;
        // 1 フレームに分ける回数の上限。極端に長いフレームで、止まったように見えるのを防ぐ。
        constexpr float MAX_STEP_COUNT = 10000.0f;

        // これより小さい拡大では割らない。
        constexpr float MIN_POSITION_SCALE = 0.000001f;

        struct ParticlePose
        {
            // 位置と回転だけの行列。
            Matrix4x4 world;
            // 根までの拡大を、回転した軸ごとに取り出したもの。
            Vector3 scale;
        };

        // 今の Transform を、根までたどって求める。Transform を変えるシステムと同じフレームに呼んでも、
        // 古い値を読まないため。回転は、行列から取り出さない。拡大が 0 だと、取り出せないため。
        [[nodiscard]] ParticlePose ComputeParticlePose(Scene& scene, Entity entity)
        {
            DirectX::XMFLOAT4X4 matrix;
            DirectX::XMStoreFloat4x4(&matrix, DirectX::XMMatrixIdentity());
            Quaternion rotation;
            std::optional<Entity> current = entity;
            bool is_self = true;
            while (current.has_value())
            {
                if (current->Has<Transform>())
                {
                    const Transform& transform = current->Read<Transform>();
                    matrix =
                        MultiplyMatrices(matrix, ComposeLocalMatrix(transform.local_scale, transform.local_rotation,
                                                                    transform.local_position));
                    rotation = is_self ? NormalizeRotation(transform.local_rotation)
                                       : ToWorldRotation(rotation, NormalizeRotation(transform.local_rotation),
                                                         {transform.local_scale.x < 0.0f ? -1.0f : 1.0f,
                                                          transform.local_scale.y < 0.0f ? -1.0f : 1.0f,
                                                          transform.local_scale.z < 0.0f ? -1.0f : 1.0f});
                }
                is_self = false;
                current = current->Has<Parent>() ? scene.FindEntity(current->Read<Parent>().parent) : std::nullopt;
            }

            ParticlePose pose;
            pose.world = MakeRotation({rotation.x, rotation.y, rotation.z, rotation.w});
            const float rows[3][3] = {{matrix._11, matrix._12, matrix._13},
                                      {matrix._21, matrix._22, matrix._23},
                                      {matrix._31, matrix._32, matrix._33}};
            float scale[3] = {};
            for (uint32_t axis = 0; axis < 3; ++axis)
            {
                scale[axis] = rows[axis][0] * pose.world.m[axis][0] + rows[axis][1] * pose.world.m[axis][1] +
                              rows[axis][2] * pose.world.m[axis][2];
            }
            pose.scale = {scale[0], scale[1], scale[2]};
            pose.world.m[3][0] = matrix._41;
            pose.world.m[3][1] = matrix._42;
            pose.world.m[3][2] = matrix._43;
            return pose;
        }

        [[nodiscard]] Vector3 ComputeParticleScale(Scene& scene, Entity entity)
        {
            return ComputeParticlePose(scene, entity).scale;
        }

        [[nodiscard]] float DivideByScale(float value, float scale)
        {
            return std::abs(scale) < MIN_POSITION_SCALE ? 0.0f : value / scale;
        }

        // rotation は平行移動の無い行列。scale は、値に掛ける拡大。
        void SetValueMatrices(ParticleStep& step, ParticleSimulationSpace space, const Matrix4x4& rotation,
                              const Vector3& scale)
        {
            const float scales[3] = {scale.x, scale.y, scale.z};
            for (uint32_t row = 0; row < 3; ++row)
            {
                for (uint32_t column = 0; column < 3; ++column)
                {
                    if (space == ParticleSimulationSpace::World)
                    {
                        step.local_value_to_particle.m[row][column] = scales[row] * rotation.m[row][column];
                        step.world_value_to_particle.m[row][column] = row == column ? scales[row] : 0.0f;
                    }
                    else
                    {
                        step.world_value_to_particle.m[row][column] =
                            DivideByScale(scales[row] * rotation.m[column][row], scales[column]);
                    }
                }
            }
        }

        // Auto Random Seed の種。始めるたびに違う値にする。同じフレームに始めた部品も、別の値になる。
        [[nodiscard]] uint32_t MakeAutomaticSeed()
        {
            static const uint32_t process_seed = std::random_device{}();
            static std::atomic<uint32_t> start_index{0};
            return MakeParticleSeed(process_seed, start_index.fetch_add(1));
        }
    }

    Matrix4x4 ComputeParticleWorld(Scene& scene, Entity entity)
    {
        return ComputeParticlePose(scene, entity).world;
    }

    ParticleScales ComputeParticleScales(Scene& scene, Entity entity)
    {
        const ParticleSystem& system = entity.Read<ParticleSystem>();
        const Vector3 whole = ComputeParticleScale(scene, entity);
        if (system.scaling_mode == ParticleScalingMode::Shape)
        {
            return {.emit_position = whole};
        }
        const Vector3 scale = system.scaling_mode == ParticleScalingMode::Hierarchy || !entity.Has<Transform>()
                                  ? whole
                                  : entity.Read<Transform>().local_scale;
        if (system.simulation_space == ParticleSimulationSpace::World)
        {
            return {.emit_position = scale, .emit_velocity = scale, .draw_size = scale};
        }
        return {.draw_position = scale, .draw_size = scale};
    }

    ParticleStep MakeParticleStep(Scene& scene, Entity entity, const Matrix4x4& previous_world, const Matrix4x4& world,
                                  const Vector3& gravity, float delta_seconds)
    {
        const ParticleScales scales = ComputeParticleScales(scene, entity);
        ParticleStep step{.delta_seconds = delta_seconds,
                          .gravity = gravity,
                          .position_scale = scales.emit_position,
                          .velocity_scale = scales.emit_velocity};
        const float moved = Length({world.m[3][0] - previous_world.m[3][0], world.m[3][1] - previous_world.m[3][1],
                                    world.m[3][2] - previous_world.m[3][2]});
        step.moved_distance = std::isfinite(moved) ? moved : 0.0f;
        Matrix4x4 rotation = world;
        rotation.m[3][0] = 0.0f;
        rotation.m[3][1] = 0.0f;
        rotation.m[3][2] = 0.0f;
        const ParticleSimulationSpace space = entity.Read<ParticleSystem>().simulation_space;
        SetValueMatrices(step, space, rotation,
                         space == ParticleSimulationSpace::World ? scales.emit_velocity : scales.draw_position);
        if (space == ParticleSimulationSpace::World)
        {
            step.previous_emitter = previous_world;
            step.emitter = world;
            return step;
        }

        // 粒の空間の重力にする。描くときに拡大を掛けても、世界で落ちる長さが変わらないように、拡大で割る。
        const Float3 local = TransformPoint({gravity.x, gravity.y, gravity.z}, Transpose(rotation));
        step.gravity = {DivideByScale(local.x, scales.draw_position.x), DivideByScale(local.y, scales.draw_position.y),
                        DivideByScale(local.z, scales.draw_position.z)};
        return step;
    }

    void StartParticleInstance(Scene& scene, Entity entity, ParticleInstance& instance, const Vector3& gravity)
    {
        const ParticleSystem& system = entity.Read<ParticleSystem>();
        const uint32_t seed = system.auto_random_seed ? MakeAutomaticSeed() : static_cast<uint32_t>(system.random_seed);
        const Matrix4x4 world = ComputeParticleWorld(scene, entity);
        instance.simulation.Start(system, seed, MakeParticleStep(scene, entity, world, world, gravity, 0.0f));
        instance.play_state = ParticlePlayState::Playing;
        instance.has_started = true;
        instance.is_stop_action_pending = true;
        instance.restarts_on_play = false;
        instance.has_previous_world = false;
    }

    void AdvanceParticleInstance(Scene& scene, Entity entity, ParticleInstance& instance, const Vector3& gravity,
                                 const FrameTime& time)
    {
        const ParticleSystem& system = entity.Read<ParticleSystem>();
        // 更新のたびに文を作るとヒープを確保するので、部品ごとに 1 回だけ出す。
        if (HasMixedVelocityModes(system) &&
            scene.GetOrCreateParticleScene().RecordWarning(entity, ParticleWarningReason::MixedVelocityModes))
        {
            LogError("Particles",
                     std::format("Particle System: Velocity over Lifetime の X、Y、Z の決め方が違う。"
                                 "3 軸とも 0 にする（{}）。",
                                 entity.Has<EntityInfo>() ? std::string_view(entity.Read<EntityInfo>().name)
                                                          : std::string_view()));
        }
        const float frame_seconds =
            system.delta_time == ParticleDeltaTime::Unscaled ? time.unscaled_delta_seconds : time.delta_seconds;
        const float seconds =
            std::max(frame_seconds * LimitParticleValue(system.simulation_speed, PARTICLE_SIMULATION_SPEED), 0.0f);
        const Matrix4x4 world = ComputeParticleWorld(scene, entity);
        // 時間が止まっているあいだに動いた距離では、粒を出さない。
        const Matrix4x4 previous = instance.has_previous_world && seconds > 0.0f ? instance.previous_world : world;

        const float count = std::clamp(std::ceil(seconds / MAX_STEP_SECONDS), 1.0f, MAX_STEP_COUNT);
        const auto step_count = static_cast<uint32_t>(count);
        Matrix4x4 step_begin = previous;
        for (uint32_t i = 0; i < step_count; ++i)
        {
            const Matrix4x4 step_end = InterpolateEmitter(previous, world, static_cast<float>(i + 1) / count);
            instance.simulation.Advance(
                system, MakeParticleStep(scene, entity, step_begin, step_end, gravity, seconds / count));
            step_begin = step_end;
        }
        instance.previous_world = world;
        instance.has_previous_world = true;
    }

    ParticleInstance* PrepareParticleInstance(Scene& scene, Entity entity, const Vector3& gravity)
    {
        ParticleScene& particles = scene.GetOrCreateParticleScene();
        ParticleInstance& instance = particles.GetOrCreate(static_cast<entt::entity>(entity.GetPickId() - 1u));
        const ParticleSystem& system = entity.Read<ParticleSystem>();
        if (!system.enabled || !IsActiveInHierarchy(scene, entity))
        {
            // 配列の容量も捨てる。無効のあいだ、メモリを持たないため。
            instance.simulation = ParticleSimulation{};
            instance.play_state = ParticlePlayState::Stopped;
            instance.has_started = false;
            instance.is_stop_action_pending = false;
            instance.restarts_on_play = false;
            instance.was_active = false;
            return nullptr;
        }
        if (!instance.was_active)
        {
            instance.was_active = true;
            particles.ForgetWarnings(entity);
            if (system.play_on_awake)
            {
                StartParticleInstance(scene, entity, instance, gravity);
            }
        }
        return &instance;
    }
}

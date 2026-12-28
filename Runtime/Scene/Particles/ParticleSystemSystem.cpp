#include "pch.h"
#include "Scene/Particles/ParticleSystemSystem.h"

#include <atomic>
#include <random>

#include "Asset/PhysicsManagerFile.h"
#include "Core/Math.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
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
        // これより小さい拡大では、重力を割らない。
        constexpr float MIN_POSITION_SCALE = 0.000001f;
        constexpr Vector3 DEFAULT_GRAVITY{0.0f, -9.81f, 0.0f};
        constexpr Vector3 ONE{1.0f, 1.0f, 1.0f};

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

        [[nodiscard]] Matrix4x4 ComputeParticleWorld(Scene& scene, Entity entity)
        {
            return ComputeParticlePose(scene, entity).world;
        }

        [[nodiscard]] Vector3 ComputeParticleScale(Scene& scene, Entity entity)
        {
            return ComputeParticlePose(scene, entity).scale;
        }

        struct ParticleScales
        {
            Vector3 emit_position = ONE;
            Vector3 emit_velocity = ONE;
            Vector3 draw_position = ONE;
            Vector3 draw_size = ONE;
        };

        // Local の粒は、描くときに今の拡大を掛ける。World の粒は、出すときの拡大を使う。
        [[nodiscard]] ParticleScales ComputeParticleScales(Scene& scene, Entity entity)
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

        [[nodiscard]] ParticleStep MakeParticleStep(Scene& scene, Entity entity, const Matrix4x4& previous_world,
                                                    const Matrix4x4& world, const Vector3& gravity, float delta_seconds)
        {
            const ParticleScales scales = ComputeParticleScales(scene, entity);
            ParticleStep step{.delta_seconds = delta_seconds,
                              .gravity = gravity,
                              .position_scale = scales.emit_position,
                              .velocity_scale = scales.emit_velocity};
            const float moved = Length({world.m[3][0] - previous_world.m[3][0], world.m[3][1] - previous_world.m[3][1],
                                        world.m[3][2] - previous_world.m[3][2]});
            step.moved_distance = std::isfinite(moved) ? moved : 0.0f;
            if (entity.Read<ParticleSystem>().simulation_space == ParticleSimulationSpace::World)
            {
                step.previous_emitter = previous_world;
                step.emitter = world;
                return step;
            }

            // 粒の空間の重力にする。描くときに拡大を掛けても、世界で落ちる長さが変わらないように、拡大で割る。
            Matrix4x4 rotation = world;
            rotation.m[3][0] = 0.0f;
            rotation.m[3][1] = 0.0f;
            rotation.m[3][2] = 0.0f;
            const Float3 local = TransformPoint({gravity.x, gravity.y, gravity.z}, Transpose(rotation));
            const auto divide = [](float value, float scale) {
                return std::abs(scale) < MIN_POSITION_SCALE ? 0.0f : value / scale;
            };
            step.gravity = {divide(local.x, scales.draw_position.x), divide(local.y, scales.draw_position.y),
                            divide(local.z, scales.draw_position.z)};
            return step;
        }

        // Auto Random Seed の種。始めるたびに違う値にする。同じフレームに始めた部品も、別の値になる。
        [[nodiscard]] uint32_t MakeAutomaticSeed()
        {
            static const uint32_t process_seed = std::random_device{}();
            static std::atomic<uint32_t> start_index{0};
            return MakeParticleSeed(process_seed, start_index.fetch_add(1));
        }

        void StartParticleInstance(Scene& scene, Entity entity, ParticleInstance& instance, const Vector3& gravity)
        {
            const ParticleSystem& system = entity.Read<ParticleSystem>();
            const uint32_t seed =
                system.auto_random_seed ? MakeAutomaticSeed() : static_cast<uint32_t>(system.random_seed);
            const Matrix4x4 world = ComputeParticleWorld(scene, entity);
            instance.simulation.Start(system, seed, MakeParticleStep(scene, entity, world, world, gravity, 0.0f));
            instance.play_state = ParticlePlayState::Playing;
            instance.is_stop_action_pending = true;
            instance.has_previous_world = false;
        }

        // 行を引き、無効と、有効に戻ったことを扱う。無効なら nullptr。
        [[nodiscard]] ParticleInstance* PrepareParticleInstance(Scene& scene, Entity entity, const Vector3& gravity)
        {
            ParticleInstance& instance =
                scene.GetOrCreateParticleScene().GetOrCreate(static_cast<entt::entity>(entity.GetPickId() - 1u));
            const ParticleSystem& system = entity.Read<ParticleSystem>();
            if (!system.enabled || !IsActiveInHierarchy(scene, entity))
            {
                // 配列の容量も捨てる。無効のあいだ、メモリを持たないため。
                instance.simulation = ParticleSimulation{};
                instance.play_state = ParticlePlayState::Stopped;
                instance.is_stop_action_pending = false;
                instance.was_active = false;
                return nullptr;
            }
            if (!instance.was_active)
            {
                instance.was_active = true;
                if (system.play_on_awake)
                {
                    StartParticleInstance(scene, entity, instance, gravity);
                }
            }
            return &instance;
        }

        void AdvanceParticleInstance(Scene& scene, Entity entity, ParticleInstance& instance, const Vector3& gravity,
                                     const FrameTime& time)
        {
            const ParticleSystem& system = entity.Read<ParticleSystem>();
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
    }

    void ParticleSystemSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        if (scene.GetParticleScene() == nullptr && !scene.HasAny<ParticleSystem>())
        {
            return;
        }
        scene.GetOrCreateParticleScene().RemoveMissing(scene);
        const Vector3 gravity =
            context.physics_settings != nullptr ? context.physics_settings->gravity : DEFAULT_GRAVITY;

        scene.ForEach<ParticleSystem>([&](Entity entity) {
            ParticleInstance* const instance = PrepareParticleInstance(scene, entity, gravity);
            if (instance == nullptr)
            {
                return;
            }
            const ParticleScales scales = ComputeParticleScales(scene, entity);
            instance->size_scale = scales.draw_size;
            instance->position_scale = scales.draw_position;
            if (instance->play_state == ParticlePlayState::Playing)
            {
                AdvanceParticleInstance(scene, entity, *instance, gravity, context.time);
            }
            // 印が真になるのは再生を始めたときだけなので、1 回の再生で 1 度だけ行う。
            if (instance->play_state != ParticlePlayState::Paused && instance->is_stop_action_pending &&
                !instance->simulation.IsEmitting() && instance->simulation.GetParticles().empty())
            {
                instance->play_state = ParticlePlayState::Stopped;
                instance->is_stop_action_pending = false;
                const ParticleStopAction action = entity.Read<ParticleSystem>().stop_action;
                if (action != ParticleStopAction::None)
                {
                    this->stop_actions.push_back({.entity = entity, .action = action});
                }
            }
        });

        // 部品を回っているあいだは、部品を足せず、エンティティも消せない。
        for (const StopAction& stop : this->stop_actions)
        {
            if (stop.action == ParticleStopAction::Destroy)
            {
                // 親と子が同じフレームに終わっても、あとで消すときに、消えたものは飛ばされる。
                scene.Destroy(stop.entity.GetGuid());
            }
            else if (stop.entity.Has<EntityInfo>())
            {
                stop.entity.Get<EntityInfo>().is_active = false;
            }
            else
            {
                stop.entity.Add(EntityInfo{.is_active = false});
            }
        }
        this->stop_actions.clear();
    }

    SDENGINE_SYSTEM(ParticleSystemSystem, FrameTiming::Simulation, .after = {"TransformSystem"}, .runs_last = true)
}

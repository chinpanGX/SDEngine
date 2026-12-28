#include "pch.h"
#include "Scene/Particles/ParticleSystemSystem.h"

#include "Asset/PhysicsManagerFile.h"
#include "Core/Math.h"
#include "Scene/EntityInfo.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticlePlayback.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 1 回に進める秒数の上限。長いフレームでも、粒の動きが短いフレームと同じになるように分ける。
        constexpr float MAX_STEP_SECONDS = 0.03f;
        // 1 フレームに分ける回数の上限。極端に長いフレームで、止まったように見えるのを防ぐ。
        constexpr float MAX_STEP_COUNT = 10000.0f;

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
            context.physics_settings != nullptr ? context.physics_settings->gravity : scene.GetGravity();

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

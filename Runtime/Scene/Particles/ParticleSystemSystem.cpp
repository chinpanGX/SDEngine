#include "pch.h"
#include "Scene/Particles/ParticleSystemSystem.h"

#include "Asset/PhysicsManagerFile.h"
#include "Scene/EntityInfo.h"
#include "Scene/Particles/ParticlePlayback.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    void ParticleSystemSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        if (scene.GetParticleScene() == nullptr && !scene.HasAny<ParticleSystem>())
        {
            return;
        }
        ParticleScene& particles = scene.GetOrCreateParticleScene();
        particles.RemoveMissing(scene);
        particles.BeginUpdate();
        particles.ClearSubSpawns();
        BuildSubEmitterLinks(scene);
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
                AdvanceParticleInstance(scene, entity, *instance, gravity, context.time, true);
            }
        });
        WarnSubEmitterCycles(scene);
        // 全部の部品を進めてから出す。親と子のどちらを先に進めても、同じ結果にするため。
        ApplySubSpawns(scene, gravity, context.time, true);
        FinishSubEmitters(scene);

        scene.ForEach<ParticleSystem>([&](Entity entity) {
            ParticleInstance* const instance = particles.Find(static_cast<entt::entity>(entity.GetPickId() - 1u));
            if (instance == nullptr)
            {
                return;
            }
            if (instance->is_registered)
            {
                instance->is_stop_action_pending = false;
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
        particles.GetSubEmitterLinks().Clear();
        particles.EndUpdate();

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

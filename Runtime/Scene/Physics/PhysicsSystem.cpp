#include "pch.h"
#include "Scene/Physics/PhysicsSystem.h"

#include "Scene/Physics/PhysicsMeshProvider.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    void PhysicsSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        const Asset::PhysicsManagerSettings& settings =
            context.physics_settings != nullptr ? *context.physics_settings : this->default_settings;
        // 最初の刻みより前の検索と、同じ条件と同じ設定で世界を作る。
        PhysicsScene* const physics = PreparePhysicsScene(scene, settings);
        if (physics != nullptr)
        {
            physics->Step(scene, context.time.delta_seconds);
        }
        if (IPhysicsMeshProvider* const meshes = GetPhysicsMeshProvider())
        {
            meshes->EndStep();
        }
    }

    SDENGINE_SYSTEM(PhysicsSystem, FrameTiming::FixedUpdate, .runs_last = true)
}

#include "pch.h"
#include "Scene/Physics/PhysicsSystem.h"

#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Physics/SphereCollider.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    void PhysicsSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        // 世界は大きなメモリを取るので、物理の部品が出てくるまで作らない。
        // 作ったあとは、部品が全部消えた刻みにも、残った体を消すために進める。
        if (scene.GetPhysicsScene() == nullptr && !scene.HasAny<Rigidbody>() && !scene.HasAny<BoxCollider>() &&
            !scene.HasAny<SphereCollider>() && !scene.HasAny<CapsuleCollider>())
        {
            return;
        }
        const Asset::PhysicsManagerSettings& settings =
            context.physics_settings != nullptr ? *context.physics_settings : this->default_settings;
        scene.GetOrCreatePhysicsScene().Step(scene, settings, context.time.delta_seconds);
    }

    SDENGINE_SYSTEM(PhysicsSystem, FrameTiming::FixedUpdate, .runs_last = true)
}

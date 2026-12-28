#include "pch.h"
#include "Scene/Physics/RigidbodyInterpolationSystem.h"

#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    void RigidbodyInterpolationSystem::Update(SystemContext& context)
    {
        PhysicsScene* physics = context.scene.GetPhysicsScene();
        if (physics != nullptr && context.fixed_clock != nullptr)
        {
            physics->WriteDisplayPoses(*context.fixed_clock);
        }
    }

    SDENGINE_SYSTEM(RigidbodyInterpolationSystem, FrameTiming::Simulation, .before = {"TransformSystem"},
                    .runs_first = true)
}

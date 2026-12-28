#include "WalkInputSystem.h"

#include "Scene/Animation/AnimatorControl.h"
#include "Scene/Animator.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "WalkInput.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(WalkInputSystem, FrameTiming::Simulation, .before = {"AnimatorSystem"})

    void WalkInputSystem::Update(SystemContext& context)
    {
        if (context.play_input == nullptr)
        {
            return;
        }
        static const AnimatorId WALK{"Walk"};
        const bool is_walking = context.play_input->IsKeyDown('W');
        context.scene.ForEach<WalkInput>([&](Entity entity) {
            if (entity.Has<Animator>())
            {
                AnimatorControl(context.scene, entity).SetBool(WALK, is_walking);
            }
        });
    }
}

#include "CharacterWalkSystem.h"

#include "CharacterWalk.h"
#include "Scene/Physics/CharacterControl.h"
#include "Scene/Physics/CharacterController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(CharacterWalkSystem, FrameTiming::Simulation)

    namespace
    {
        // 押しているキーから、-1、0、1 のどれかを返す。
        [[nodiscard]] float GetAxis(const PlayInput& input, char positive, char negative)
        {
            return (input.IsKeyDown(positive) ? 1.0f : 0.0f) - (input.IsKeyDown(negative) ? 1.0f : 0.0f);
        }
    }

    void CharacterWalkSystem::Update(SystemContext& context)
    {
        context.scene.ForEach<CharacterWalk>([&](Entity entity) {
            if (!entity.Has<CharacterController>())
            {
                return;
            }
            CharacterWalk& walk = entity.Get<CharacterWalk>();
            Vector3 speed;
            if (walk.turn_seconds > 0.0f)
            {
                walk.elapsed_seconds += context.time.delta_seconds;
                const bool is_returning = static_cast<int>(walk.elapsed_seconds / walk.turn_seconds) % 2 == 1;
                const float signed_speed = is_returning ? -walk.speed : walk.speed;
                // ローカルの Z の向き。
                const Quaternion q = entity.Read<Transform>().local_rotation;
                speed = {2.0f * (q.x * q.z + q.w * q.y) * signed_speed, 0.0f,
                         (1.0f - 2.0f * (q.x * q.x + q.y * q.y)) * signed_speed};
            }
            else if (context.play_input != nullptr)
            {
                speed = {GetAxis(*context.play_input, 'D', 'A') * walk.speed, 0.0f,
                         GetAxis(*context.play_input, 'W', 'S') * walk.speed};
            }
            static_cast<void>(CharacterControl(context.scene, entity).SimpleMove(speed));
        });
    }
}

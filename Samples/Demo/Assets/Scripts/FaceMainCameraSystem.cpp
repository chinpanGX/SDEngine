#include "FaceMainCameraSystem.h"

#include <cmath>
#include <optional>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "FaceMainCamera.h"
#include "Scene/LocalToWorld.h"
#include "Scene/MainCamera.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(FaceMainCameraSystem, FrameTiming::Simulation, .before = {"TransformSystem"},
                    .after = {"CameraBrainSystem"})

    namespace
    {
        // これより近いと、向きが決まらない。
        constexpr float MIN_DISTANCE = 0.0001f;
        // 向きと +Y の内積の絶対値がこれを超えると、上の向きが決まらない（約 0.8 度）。
        constexpr float MAX_UP_DOT = 0.9999f;
    }

    void FaceMainCameraSystem::Update(SystemContext& context)
    {
        const std::optional<Entity> camera = FindMainCamera(context.scene);
        if (!camera.has_value() || !camera->Has<LocalToWorld>())
        {
            return;
        }
        const DirectX::XMFLOAT4X4& camera_world = camera->Read<LocalToWorld>().matrix;
        const Float3 camera_position{camera_world._41, camera_world._42, camera_world._43};

        context.scene.ForEach<FaceMainCamera>([&](Entity entity) {
            if (!entity.Has<Transform>())
            {
                return;
            }
            // 親を持たない前提なので、ローカルの位置がワールドの位置になる。
            const Vector3 position = entity.Read<Transform>().local_position;
            const Float3 away{position.x - camera_position.x, position.y - camera_position.y,
                              position.z - camera_position.z};
            const float distance = Length(away);
            // MakeLookRotation は、向きと上が平行かを見ない。
            if (!(distance > MIN_DISTANCE) || std::abs(away.y / distance) > MAX_UP_DOT)
            {
                return;
            }
            const Float4 look = MakeLookRotation(away, {0.0f, 1.0f, 0.0f});
            const Quaternion rotation{look.x, look.y, look.z, look.w};
            // 同じ値なら Get しない（世代番号を進めない）。
            if (entity.Read<Transform>().local_rotation != rotation)
            {
                entity.Get<Transform>().local_rotation = rotation;
            }
        });
    }
}

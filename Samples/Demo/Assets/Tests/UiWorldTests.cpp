#include <optional>

#include "../Scripts/FaceMainCamera.h"
#include "Core/Math.h"
#include "DemoTestHelpers.h"
#include "Scene/Entity.h"
#include "Scene/LocalToWorld.h"
#include "Scene/MainCamera.h"
#include "Scene/ScriptTest.h"
#include "Scene/Transform.h"

using SDEngine::Float3;
using SDEngine::Scene::Entity;
using SDEngine::Scene::FaceMainCamera;
using SDEngine::Scene::LocalToWorld;
using SDEngine::Scene::Transform;

namespace
{
    // 板の +Z の向き（ワールド）。LocalToWorld が無ければ 0。
    Float3 PlateForward(const Entity& plate)
    {
        if (!plate.Has<LocalToWorld>())
        {
            return {};
        }
        const DirectX::XMFLOAT4X4& world = plate.Read<LocalToWorld>().matrix;
        return SDEngine::Normalize({world._31, world._32, world._33}, {});
    }

    // カメラから板への向き。
    Float3 AwayFromCamera(const Entity& plate, const Entity& camera)
    {
        const auto plate_position = plate.Read<Transform>().local_position;
        const auto camera_position = camera.Read<Transform>().local_position;
        return SDEngine::Normalize({plate_position.x - camera_position.x, plate_position.y - camera_position.y,
                                    plate_position.z - camera_position.z},
                                   {});
    }
}

SDENGINE_PLAY_TEST(NamePlateFacesTheCamera, "Assets/Scenes/demo_ui_world.scene")
{
    const std::optional<Entity> plate = FindFirst<FaceMainCamera>(ctx.GetScene());
    std::optional<Entity> camera = SDEngine::Scene::FindMainCamera(ctx.GetScene());
    SDENGINE_CHECK(plate.has_value() && camera.has_value());
    if (!plate.has_value() || !camera.has_value())
    {
        return;
    }

    // UI の表は -Z の側なので、+Z がカメラから離れる向きなら、カメラから読める。
    ctx.Step(2);
    const Float3 first = PlateForward(*plate);
    SDENGINE_CHECK(SDEngine::Dot(first, AwayFromCamera(*plate, *camera)) >= 0.999f);

    camera->Get<Transform>().local_position = {3.0f, 2.0f, -3.0f};
    ctx.Step(2);
    const Float3 second = PlateForward(*plate);
    SDENGINE_CHECK(SDEngine::Dot(second, AwayFromCamera(*plate, *camera)) >= 0.999f);

    // カメラを動かしたあとで、板が向きを変えている。
    SDENGINE_CHECK(SDEngine::Dot(first, second) <= 0.9f);
}

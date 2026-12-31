#include <algorithm>
#include <optional>
#include <string_view>

#include "../Scripts/CharacterWalk.h"
#include "Scene/EntityInfo.h"
#include "Scene/KeyCode.h"
#include "Scene/ScriptTest.h"
#include "Scene/Transform.h"

using SDEngine::Vector3;
using SDEngine::Scene::CharacterWalk;
using SDEngine::Scene::Entity;
using SDEngine::Scene::EntityInfo;
using SDEngine::Scene::KeyCode;
using SDEngine::Scene::Transform;

namespace
{
    std::optional<Entity> FindWalker(SDEngine::Scene::Scene& scene, std::string_view name)
    {
        std::optional<Entity> found;
        scene.ForEach<CharacterWalk>([&](Entity entity) {
            if (entity.Read<EntityInfo>().name == name)
            {
                found = entity;
            }
        });
        return found;
    }
}

SDENGINE_PLAY_TEST(CharacterWalkSceneWalks, "Assets/Scenes/CharacterController.scene")
{
    const auto walker = FindWalker(ctx.GetScene(), "Walker");
    const auto player = FindWalker(ctx.GetScene(), "Player");
    SDENGINE_CHECK(walker.has_value());
    SDENGINE_CHECK(player.has_value());
    if (!walker.has_value() || !player.has_value())
    {
        return;
    }
    // どちらも根なので、ローカルの位置がワールドの位置になる。
    const auto position = [](const Entity& entity) { return entity.Read<Transform>().local_position; };
    const Vector3 walker_start = position(*walker);
    const Vector3 player_start = position(*player);
    float farthest_z = walker_start.z;
    float highest_y = walker_start.y;
    float returned = 0.0f;
    for (int frame = 0; frame < 300; ++frame)
    {
        ctx.Step(1);
        const Vector3 now = position(*walker);
        farthest_z = std::max(farthest_z, now.z);
        highest_y = std::max(highest_y, now.y);
        returned = std::max(returned, farthest_z - now.z);
    }
    // Walker は、1 m 以上進んでから戻る。途中で Low Step（高さ 0.25）に上る。
    SDENGINE_CHECK(farthest_z - walker_start.z >= 1.0f);
    SDENGINE_CHECK(returned >= 1.0f);
    SDENGINE_CHECK(highest_y >= walker_start.y + 0.2f);

    // Player は、W を押しているあいだだけ +Z へ動く。
    const Vector3 idle = position(*player);
    SDENGINE_CHECK(idle.z - player_start.z < 0.01f && player_start.z - idle.z < 0.01f);
    ctx.PressKey(KeyCode::W);
    ctx.Step(60);
    const Vector3 walked = position(*player);
    SDENGINE_CHECK(walked.z - idle.z >= 1.0f);
    SDENGINE_CHECK(walked.x - idle.x < 0.01f && idle.x - walked.x < 0.01f);
    ctx.ReleaseKey(KeyCode::W);
    ctx.Step(10);
    const Vector3 stopped = position(*player);
    ctx.Step(30);
    const Vector3 later = position(*player);
    SDENGINE_CHECK(later.z - stopped.z < 0.01f && stopped.z - later.z < 0.01f);
}

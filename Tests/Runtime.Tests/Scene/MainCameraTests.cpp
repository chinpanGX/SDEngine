#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/MainCamera.h"
#include "Scene/Scene.h"

using SDEngine::Tests::TestGuid;
using namespace SDEngine::Scene;

namespace
{
    Entity AddCamera(Scene& scene, uint32_t id, const char* tag, bool enabled = true)
    {
        auto entity = scene.CreateEntity(TestGuid(id));
        REQUIRE(entity.has_value());
        entity->Add(Camera{.enabled = enabled});
        entity->Add(EntityInfo{.tag_string = tag});
        return *entity;
    }
}

// 受け入れ条件（FR-GV-01 のメインカメラの選び方）
TEST_CASE("FindMainCamera picks the first MainCamera in hierarchy order")
{
    Scene scene;
    CHECK_FALSE(FindMainCamera(scene).has_value());
    AddCamera(scene, 1, "Untagged");
    const Entity first = AddCamera(scene, 2, "MainCamera");
    const Entity second = AddCamera(scene, 3, "MainCamera");
    REQUIRE(FindMainCamera(scene).has_value());
    CHECK(FindMainCamera(scene)->GetGuid() == first.GetGuid());
    scene.MoveToRoot(second, 0);
    CHECK(FindMainCamera(scene)->GetGuid() == second.GetGuid());
}

TEST_CASE("FindMainCamera skips disabled and inactive cameras and finds children")
{
    Scene scene;
    AddCamera(scene, 1, "MainCamera", false);
    const Entity inactive = AddCamera(scene, 2, "MainCamera");
    inactive.Get<EntityInfo>().is_active = false;
    CHECK_FALSE(FindMainCamera(scene).has_value());

    const Entity parent = AddCamera(scene, 3, "Untagged");
    const Entity child = AddCamera(scene, 4, "MainCamera");
    REQUIRE(scene.SetParent(child, parent, 0).has_value());
    REQUIRE(FindMainCamera(scene).has_value());
    CHECK(FindMainCamera(scene)->GetGuid() == child.GetGuid());
}

#include <ostream>
#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneError.h"

using SDEngine::Tests::TestGuid;

// 受け入れ条件 1: 作成と削除（FR-ECS-01）
TEST_CASE("an entity is created with its GUID and removed from the table when destroyed")
{
    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    auto entity = scene.CreateEntity(guid);
    REQUIRE(entity.has_value());
    CHECK(scene.FindEntity(guid).has_value());
    CHECK(entity->GetGuid() == guid);
    CHECK(entity->IsValid());
    CHECK(scene.GetEntityCount() == 1);

    scene.DestroyEntity(*entity);
    CHECK_FALSE(scene.FindEntity(guid).has_value());
    CHECK(scene.GetEntityCount() == 0);
    CHECK_FALSE(entity->IsValid());
}

TEST_CASE("creating a live GUID twice fails, and the GUID can be used again after destroy (undo)")
{
    SDEngine::Scene::Scene scene;
    auto first = scene.CreateEntity(TestGuid(1));
    REQUIRE(first.has_value());
    const auto duplicate = scene.CreateEntity(TestGuid(1));
    REQUIRE_FALSE(duplicate.has_value());
    CHECK(duplicate.error() == SDEngine::Scene::SceneError::DuplicateGuid);
    CHECK(scene.GetEntityCount() == 1);

    scene.DestroyEntity(*first);
    const auto restored = scene.CreateEntity(TestGuid(1));
    REQUIRE(restored.has_value());
    CHECK(restored->GetGuid() == TestGuid(1));
    // 削除した古い値は、同じ GUID で作り直したあとも無効のまま（EnTT の世代）
    CHECK_FALSE(first->IsValid());
}

TEST_CASE("entities with different GUIDs are found separately")
{
    SDEngine::Scene::Scene scene;
    REQUIRE(scene.CreateEntity(TestGuid(1)).has_value());
    REQUIRE(scene.CreateEntity(TestGuid(2)).has_value());
    CHECK(scene.GetEntityCount() == 2);

    const auto found = scene.FindEntity(TestGuid(2));
    REQUIRE(found.has_value());
    CHECK(found->GetGuid() == TestGuid(2));
    CHECK_FALSE(scene.FindEntity(TestGuid(3)).has_value());
}

#include <memory>
#include <ostream>

#include <doctest/doctest.h>

#include "Common/SyncTestData.h"
#include "Common/TestGuid.h"
#include "Scene/Scene.h"
#include "Scene/SceneHolder.h"
#include "Scene/WorldSwap.h"

TEST_CASE("RebuildFromSceneYaml makes a new Scene from the scene file text")
{
    const auto scene = SDEngine::Scene::RebuildFromSceneYaml(SDEngine::Tests::ReadSyncData("digest_scene.scene"));
    REQUIRE(scene.has_value());
    CHECK((*scene)->GetEntityCount() == 4);
}

TEST_CASE("a broken YAML returns an error and does not touch the current world")
{
    SDEngine::Scene::SceneHolder holder(std::make_unique<SDEngine::Scene::Scene>());
    REQUIRE(holder.Get().CreateEntity(SDEngine::Tests::TestGuid(1)).has_value());

    const auto rebuilt = SDEngine::Scene::RebuildFromSceneYaml("--- !u!1 &1\nGameObject: [unclosed\n");
    CHECK_FALSE(rebuilt.has_value());
    CHECK(holder.Get().GetEntityCount() == 1);
    CHECK(holder.GetReplaceCount() == 0);
}

TEST_CASE("SceneHolder::Replace switches the Scene that Get returns")
{
    SDEngine::Scene::SceneHolder holder(std::make_unique<SDEngine::Scene::Scene>());
    const SDEngine::Scene::Scene* before = &holder.Get();
    auto next = SDEngine::Scene::RebuildFromSceneYaml(SDEngine::Tests::ReadSyncData("digest_scene.scene"));
    REQUIRE(next.has_value());
    holder.Replace(std::move(*next));
    CHECK(&holder.Get() != before);
    CHECK(holder.Get().GetEntityCount() == 4);
    CHECK(holder.GetReplaceCount() == 1);
}

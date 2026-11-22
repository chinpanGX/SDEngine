#include <ostream>
#include <cstdint>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

using SDEngine::Tests::TestGuid;

namespace
{
    struct TestHealth
    {
        int32_t value = 100;
    };

    struct TestSpeed
    {
        float value = 1.0f;
    };

    // データだけの構造体でないもの（集成体でない）
    class TestNotComponent
    {
      public:
        explicit TestNotComponent(int32_t value) : value(value)
        {
        }

      private:
        int32_t value;
    };
}

static_assert(SDEngine::Scene::Component<TestHealth>);
static_assert(SDEngine::Scene::Component<SDEngine::Scene::EntityGuid>);
static_assert(!SDEngine::Scene::Component<TestNotComponent>);

// 受け入れ条件 1: 追加と削除（FR-ECS-01）
TEST_CASE("a component is added, read and removed")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(TestHealth{.value = 5});
    REQUIRE(entity->Has<TestHealth>());
    CHECK(entity->Get<TestHealth>().value == 5);
    entity->Remove<TestHealth>();
    CHECK_FALSE(entity->Has<TestHealth>());
}

TEST_CASE("components are kept per entity and per type")
{
    SDEngine::Scene::Scene scene;
    auto first = scene.CreateEntity(TestGuid(1));
    auto second = scene.CreateEntity(TestGuid(2));
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());

    first->Add(TestHealth{.value = 1});
    first->Add(TestSpeed{.value = 2.0f});
    second->Add(TestHealth{.value = 3});

    CHECK(first->Get<TestHealth>().value == 1);
    CHECK(first->Get<TestSpeed>().value == 2.0f);
    CHECK(second->Get<TestHealth>().value == 3);
    CHECK_FALSE(second->Has<TestSpeed>());

    first->Get<TestHealth>().value = 10;
    CHECK(first->Get<TestHealth>().value == 10);
    CHECK(second->Get<TestHealth>().value == 3);

    first->Remove<TestHealth>();
    CHECK_FALSE(first->Has<TestHealth>());
    CHECK(first->Has<TestSpeed>());
    CHECK(second->Has<TestHealth>());
}

TEST_CASE("an entity carries its GUID as a component")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(7));
    REQUIRE(entity.has_value());
    REQUIRE(entity->Has<SDEngine::Scene::EntityGuid>());
    CHECK(entity->GetGuid() == TestGuid(7));
}

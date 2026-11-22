#include <ostream>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneError.h"

using SDEngine::Tests::TestGuid;

namespace
{
    std::vector<SDEngine::Guid> ChildGuids(const SDEngine::Scene::Entity& entity)
    {
        if (!entity.Has<SDEngine::Scene::Children>())
        {
            return {};
        }
        return entity.Get<SDEngine::Scene::Children>().children;
    }
}

TEST_CASE("SetParent keeps the sibling order and rejects a cycle")
{
    SDEngine::Scene::Scene scene;
    auto root = *scene.CreateEntity(TestGuid(1));
    auto a = *scene.CreateEntity(TestGuid(2));
    auto b = *scene.CreateEntity(TestGuid(3));
    REQUIRE(scene.SetParent(a, root, 0).has_value());
    REQUIRE(scene.SetParent(b, root, 0).has_value()); // b を a の前に入れる
    CHECK(ChildGuids(root) == std::vector{TestGuid(3), TestGuid(2)});

    const auto cycle = scene.SetParent(root, a, 0);
    REQUIRE_FALSE(cycle.has_value());
    CHECK(cycle.error() == SDEngine::Scene::SceneError::HierarchyCycle);
    CHECK(ChildGuids(root) == std::vector{TestGuid(3), TestGuid(2)});
    CHECK_FALSE(root.Has<SDEngine::Scene::Parent>());

    const auto self = scene.SetParent(a, a, 0);
    REQUIRE_FALSE(self.has_value());
    CHECK(self.error() == SDEngine::Scene::SceneError::HierarchyCycle);
}

TEST_CASE("SetParent moves a child between parents and reorders within a parent")
{
    SDEngine::Scene::Scene scene;
    auto p = *scene.CreateEntity(TestGuid(1));
    auto q = *scene.CreateEntity(TestGuid(2));
    auto a = *scene.CreateEntity(TestGuid(3));
    auto b = *scene.CreateEntity(TestGuid(4));
    auto c = *scene.CreateEntity(TestGuid(5));
    REQUIRE(scene.SetParent(a, p, 99).has_value()); // index が多いときは末尾
    REQUIRE(scene.SetParent(b, p, 99).has_value());
    REQUIRE(scene.SetParent(c, p, 99).has_value());
    CHECK(ChildGuids(p) == std::vector{TestGuid(3), TestGuid(4), TestGuid(5)});

    REQUIRE(scene.SetParent(c, p, 0).has_value()); // 同じ親の中で並べ替え
    CHECK(ChildGuids(p) == std::vector{TestGuid(5), TestGuid(3), TestGuid(4)});

    REQUIRE(scene.SetParent(a, q, 0).has_value()); // 別の親へ
    CHECK(ChildGuids(p) == std::vector{TestGuid(5), TestGuid(4)});
    CHECK(ChildGuids(q) == std::vector{TestGuid(3)});
    CHECK(a.Get<SDEngine::Scene::Parent>().parent == TestGuid(2));

    // 子を持たなくなった親は Children を持たない
    scene.MoveToRoot(a, 0);
    CHECK_FALSE(q.Has<SDEngine::Scene::Children>());
    CHECK_FALSE(a.Has<SDEngine::Scene::Parent>());
}

TEST_CASE("the order of the root entities is kept by the scene")
{
    SDEngine::Scene::Scene scene;
    auto a = *scene.CreateEntity(TestGuid(1));
    auto b = *scene.CreateEntity(TestGuid(2));
    auto c = *scene.CreateEntity(TestGuid(3));
    CHECK(std::vector<SDEngine::Guid>(scene.GetRootGuids().begin(), scene.GetRootGuids().end()) ==
          std::vector{TestGuid(1), TestGuid(2), TestGuid(3)});

    scene.MoveToRoot(c, 0);
    CHECK(std::vector<SDEngine::Guid>(scene.GetRootGuids().begin(), scene.GetRootGuids().end()) ==
          std::vector{TestGuid(3), TestGuid(1), TestGuid(2)});

    REQUIRE(scene.SetParent(a, b, 0).has_value()); // 子になると根の並びから外れる
    CHECK(std::vector<SDEngine::Guid>(scene.GetRootGuids().begin(), scene.GetRootGuids().end()) ==
          std::vector{TestGuid(3), TestGuid(2)});
}

TEST_CASE("destroying a parent destroys its descendants and their GUIDs")
{
    SDEngine::Scene::Scene scene;
    auto root = *scene.CreateEntity(TestGuid(1));
    auto a = *scene.CreateEntity(TestGuid(2));
    auto b = *scene.CreateEntity(TestGuid(3));
    auto other = *scene.CreateEntity(TestGuid(4));
    REQUIRE(scene.SetParent(a, root, 0).has_value());
    REQUIRE(scene.SetParent(b, a, 0).has_value());

    scene.DestroyEntity(root);
    CHECK_FALSE(scene.FindEntity(TestGuid(1)).has_value());
    CHECK_FALSE(scene.FindEntity(TestGuid(2)).has_value());
    CHECK_FALSE(scene.FindEntity(TestGuid(3)).has_value());
    CHECK(scene.FindEntity(TestGuid(4)).has_value());
    CHECK(scene.GetEntityCount() == 1);
    CHECK(scene.GetRootGuids().size() == 1);
    CHECK_FALSE(b.IsValid());
}

TEST_CASE("destroying a child removes it from the parent's children")
{
    SDEngine::Scene::Scene scene;
    auto root = *scene.CreateEntity(TestGuid(1));
    auto a = *scene.CreateEntity(TestGuid(2));
    auto b = *scene.CreateEntity(TestGuid(3));
    REQUIRE(scene.SetParent(a, root, 0).has_value());
    REQUIRE(scene.SetParent(b, root, 1).has_value());

    scene.DestroyEntity(a);
    CHECK(ChildGuids(root) == std::vector{TestGuid(3)});
    scene.DestroyEntity(b);
    CHECK_FALSE(root.Has<SDEngine::Scene::Children>());
}

TEST_CASE("Parent and Children are runtime only and are not written to the schema")
{
    for (const std::string_view name : {"Parent", "Children", "LocalToWorld"})
    {
        CAPTURE(name);
        const auto info = SDEngine::TypeRegistry::Get().FindComponent(name);
        REQUIRE(info.has_value());
        CHECK(info->get().runtime_only);
    }
}
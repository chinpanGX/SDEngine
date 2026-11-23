#include <cstdint>
#include <set>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

using SDEngine::Tests::TestGuid;

// クリック選択（FR-SV-04）の、ID バッファの番号とエンティティの対応（U-04）。
TEST_CASE("a pick id is not zero, differs for each entity, and finds the entity again")
{
    SDEngine::Scene::Scene scene;
    std::set<uint32_t> ids;
    for (uint32_t n = 1; n <= 20; ++n)
    {
        const auto entity = *scene.CreateEntity(TestGuid(n));
        const uint32_t id = entity.GetPickId();
        CHECK(id != 0u);
        CHECK(ids.insert(id).second);
        const auto found = scene.FindEntityByPickId(id);
        REQUIRE(found.has_value());
        CHECK(found->GetGuid() == TestGuid(n));
    }
    // 0 は無しの印。
    CHECK_FALSE(scene.FindEntityByPickId(0).has_value());
    // 作っていない番号。
    CHECK_FALSE(scene.FindEntityByPickId(1000).has_value());
}

TEST_CASE("the pick id of a destroyed entity does not find an entity, even after the same slot is used again")
{
    SDEngine::Scene::Scene scene;
    const auto first = *scene.CreateEntity(TestGuid(1));
    const uint32_t first_id = first.GetPickId();
    scene.DestroyEntity(first);
    CHECK_FALSE(scene.FindEntityByPickId(first_id).has_value());

    // 同じ GUID で作り直し（Undo）、別のエンティティも作る。古い番号は、どれも指さない。
    const auto restored = *scene.CreateEntity(TestGuid(1));
    const auto other = *scene.CreateEntity(TestGuid(2));
    CHECK(restored.GetPickId() != first_id);
    CHECK(other.GetPickId() != first_id);
    CHECK_FALSE(scene.FindEntityByPickId(first_id).has_value());
    CHECK(scene.FindEntityByPickId(restored.GetPickId())->GetGuid() == TestGuid(1));
}

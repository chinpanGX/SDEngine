#include <ostream>

#include <doctest/doctest.h>

#include "Common/SyncTestData.h"
#include "EditorLink/FaultInjector.h"
#include "Scene/Entity.h"
#include "Scene/SceneDigest.h"
#include "Scene/Transform.h"
#include "Scene/WorldSwap.h"

namespace
{
    const char* const CUBE = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a103";
}

TEST_CASE("--fault corrupt changes the field once and the digest moves")
{
    auto scene = SDEngine::Scene::RebuildFromSceneYaml(SDEngine::Tests::ReadSyncData("digest_scene.scene"));
    REQUIRE(scene.has_value());
    const auto before = SDEngine::Scene::ComputeSceneDigest(**scene);

    auto injector = SDEngine::EditorLink::FaultInjector::ParseCorrupt(std::string(CUBE) + ":localPosition");
    REQUIRE(injector.has_value());
    CHECK(injector->Apply(**scene));
    const auto after = SDEngine::Scene::ComputeSceneDigest(**scene);
    CHECK_FALSE(before == after);
    CHECK(injector->IsDone());

    // 1 度だけ。全体送り直しのあとにもう一度壊さない。
    CHECK_FALSE(injector->Apply(**scene));
    CHECK(after == SDEngine::Scene::ComputeSceneDigest(**scene));
}

TEST_CASE("a malformed --fault value is refused")
{
    CHECK_FALSE(SDEngine::EditorLink::FaultInjector::ParseCorrupt("nope").has_value());
    CHECK_FALSE(SDEngine::EditorLink::FaultInjector::ParseCorrupt("zz:localPosition").has_value());
}

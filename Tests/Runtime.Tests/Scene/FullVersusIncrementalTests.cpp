#include <memory>
#include <ostream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/SyncTestData.h"
#include "Core/Hash64.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "Scene/Scene.h"
#include "Scene/SceneDigest.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"

// 受け入れ条件 1（FR-EDT-14）。台本は C# が作って置いたもの（Tests/Data/Sync/edit_script_01.json）
TEST_CASE("applying the edits one by one and sending the whole scene give the same world")
{
    const nlohmann::json script = SDEngine::Tests::ReadSyncJson("edit_script_01.json");
    SDEngine::Scene::SceneHolder incremental(std::make_unique<SDEngine::Scene::Scene>());
    SDEngine::EditorLink::SyncReceiver receiver(incremental);
    for (const nlohmann::json& command : script["commands"])
    {
        const auto envelope = SDEngine::EditorLink::Envelope::Parse(command.dump());
        REQUIRE(envelope.has_value());
        REQUIRE(receiver.Receive(*envelope));
    }
    receiver.ApplyFrame();
    CHECK(receiver.GetLastAppliedSeq() == static_cast<int32_t>(script["commands"].size()));

    SDEngine::Scene::Scene full;
    REQUIRE(SDEngine::Scene::LoadSceneYaml(full, script["finalSceneYaml"].get<std::string>()).has_value());
    const auto incremental_digest = SDEngine::Scene::ComputeSceneDigest(incremental.Get());
    CHECK(incremental_digest == SDEngine::Scene::ComputeSceneDigest(full));
    CHECK(SDEngine::FormatHash(incremental_digest.value) == script["digest"].get<std::string>());
    CHECK(incremental_digest.entity_count == script["entityCount"].get<uint32_t>());

    const auto incremental_yaml = SDEngine::Scene::WriteSceneYaml(incremental.Get());
    const auto full_yaml = SDEngine::Scene::WriteSceneYaml(full);
    REQUIRE(incremental_yaml.has_value());
    REQUIRE(full_yaml.has_value());
    CHECK(*incremental_yaml == *full_yaml);
}

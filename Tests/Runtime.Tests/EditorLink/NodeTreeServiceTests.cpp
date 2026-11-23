#include <filesystem>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "EditorLink/NodeTreeService.h"

// FR-PLC-02: QueryNodeTree。GUID の表でモデルを引き、ノード構成（ノード、メッシュ、マテリアル）を答える。
namespace
{
    using SDEngine::Asset::AssetRegistry;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::MakeEnvelope;
    using SDEngine::EditorLink::MessageKind;
    using SDEngine::EditorLink::NodeTreeService;
    using SDEngine::EditorLink::QueryNodeTree;
    using SDEngine::EditorLink::QueryNodeTreeResult;
    using SDEngine::EditorLink::ReadMessage;

    // Tests/Data/Placement/ の barrel（glTF。メッシュ 1、マテリアル 1、ノード 1）の GUID（.meta に書いてある）。
    constexpr const char* BARREL_GUID = "b4a11e10000000000000000000000001";

    // 一時のプロジェクトの Assets/Models/ に barrel を写す。
    std::filesystem::path MakeProject()
    {
        const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
        const std::filesystem::path models = root / "Assets" / "Models";
        std::filesystem::create_directories(models);
        for (const char* name : {"barrel.gltf", "barrel.bin", "hexagons_medieval.png", "barrel.gltf.meta"})
        {
            const std::u8string source =
                std::filesystem::path(SDEngine::Tests::TestDataPath(std::string("Placement/") + name)).u8string();
            std::filesystem::copy_file(std::filesystem::path(source), models / name,
                                       std::filesystem::copy_options::overwrite_existing);
        }
        return root;
    }
}

TEST_CASE("QueryNodeTree answers the nodes, meshes and materials of a glTF found by its GUID")
{
    const std::filesystem::path root = MakeProject();
    AssetRegistry registry;
    registry.Scan(root);
    std::vector<Envelope> sent;
    NodeTreeService service([&sent](const Envelope& envelope) { sent.push_back(envelope); }, registry, root);

    Envelope query = MakeEnvelope(QueryNodeTree{.guid = BARREL_GUID});
    query.corr = 77;
    REQUIRE(service.HandleMessage(query));

    REQUIRE(sent.size() == 1);
    CHECK(sent[0].kind == MessageKind::Response);
    CHECK(sent[0].corr == 77);
    CHECK(sent[0].ok == true);
    const auto result = ReadMessage<QueryNodeTreeResult>(sent[0]);
    REQUIRE(result.has_value());
    CHECK(result->found);
    REQUIRE(result->nodes.size() == 1);
    CHECK(result->nodes[0]["name"] == "barrel");
    CHECK(result->nodes[0]["parent"] == -1);
    CHECK(result->nodes[0]["mesh"] == 0);
    CHECK(result->nodes[0]["translation"].size() == 3);
    CHECK(result->nodes[0]["rotation"].size() == 4);
    CHECK(result->nodes[0]["scale"].size() == 3);
    REQUIRE(result->meshes.size() == 1);
    CHECK(result->meshes[0]["name"] == "barrel");
    REQUIRE(result->meshes[0]["materials"].size() == 1);
    CHECK(result->meshes[0]["materials"][0] == 0);
    REQUIRE(result->materials.size() == 1);
    CHECK(result->materials[0]["name"] == "hexagons_medieval");
    std::filesystem::remove_all(root);
}

TEST_CASE("QueryNodeTree answers found = false with the reason for an unknown GUID and a bad body")
{
    const std::filesystem::path root = MakeProject();
    AssetRegistry registry;
    registry.Scan(root);
    std::vector<Envelope> sent;
    NodeTreeService service([&sent](const Envelope& envelope) { sent.push_back(envelope); }, registry, root);

    Envelope unknown = MakeEnvelope(QueryNodeTree{.guid = "00000000000000000000000000000009"});
    unknown.corr = 1;
    REQUIRE(service.HandleMessage(unknown));
    Envelope malformed = MakeEnvelope(QueryNodeTree{});
    malformed.body = nlohmann::json{{"guid", 5}};
    malformed.corr = 2;
    REQUIRE(service.HandleMessage(malformed));

    REQUIRE(sent.size() == 2);
    for (const Envelope& response : sent)
    {
        const auto result = ReadMessage<QueryNodeTreeResult>(response);
        REQUIRE(result.has_value());
        CHECK_FALSE(result->found);
        CHECK_FALSE(result->error.empty());
        CHECK(result->nodes.empty());
    }
    CHECK(sent[0].corr == 1);
    CHECK(sent[1].corr == 2);

    // 別の種類のメッセージには何もしない。
    CHECK_FALSE(service.HandleMessage(MakeEnvelope(QueryNodeTreeResult{})));
    CHECK(sent.size() == 2);
    std::filesystem::remove_all(root);
}

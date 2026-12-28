#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/SceneFile.h"
#include "Asset/SceneGuidRemap.h"
#include "Common/TestGuid.h"
#include "Core/Guid.h"
#include "Core/Reflection/ClassId.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneManagerTestScene.h"

// 読むシーンの GUID のうち、使われているものだけを付け直す。
namespace
{
    using SDEngine::Guid;
    using SDEngine::Asset::RemapSceneGuids;
    using SDEngine::Asset::SceneDocumentData;
    using SDEngine::Asset::SceneFileData;
    using SDEngine::Tests::SwitchEntity;
    using SDEngine::Tests::TestGuid;

    const std::array<SwitchEntity, 3> ENTITIES = {{
        {.id = 1, .name = "First"},
        {.id = 2, .name = "Second"},
        {.id = 3, .name = "Third"},
    }};

    SceneFileData MakeFile()
    {
        auto file = SDEngine::Asset::ParseSceneYaml(SDEngine::Tests::MakeSceneYaml(ENTITIES));
        REQUIRE(file.has_value());
        return *file;
    }

    // 書いた順の GameObject。
    std::vector<std::reference_wrapper<SceneDocumentData>> GameObjects(SceneFileData& file)
    {
        std::vector<std::reference_wrapper<SceneDocumentData>> objects;
        for (SceneDocumentData& document : file.documents)
        {
            if (document.class_id == static_cast<int32_t>(SDEngine::ClassId::GameObject))
            {
                objects.push_back(document);
            }
        }
        REQUIRE(objects.size() == ENTITIES.size());
        return objects;
    }

    std::vector<std::optional<std::string>> GuidTexts(SceneFileData& file)
    {
        std::vector<std::optional<std::string>> texts;
        for (const SceneDocumentData& document : GameObjects(file))
        {
            texts.push_back(document.entity_guid);
        }
        return texts;
    }

    // 何も付け直さず、BuildWorld が 2 番目の GameObject の行で断る。
    void CheckLeftToBuildWorld(SceneFileData& file, const std::function<bool(const Guid&)>& is_taken)
    {
        const auto before = GuidTexts(file);
        CHECK(RemapSceneGuids(file, is_taken, 1).empty());
        CHECK(GuidTexts(file) == before);
        SDEngine::Scene::Scene scene;
        const auto built = SDEngine::Scene::BuildWorld(scene, file);
        REQUIRE_FALSE(built.has_value());
        CHECK(built.error().line == GameObjects(file)[1].get().line);
    }
}

TEST_CASE("scene guid remap: only taken guids change")
{
    SceneFileData file = MakeFile();
    std::vector<int64_t> file_ids;
    for (const SceneDocumentData& document : file.documents)
    {
        file_ids.push_back(document.file_id);
    }

    const auto remaps = RemapSceneGuids(file, [](const Guid& guid) { return guid == TestGuid(2); }, 1);
    REQUIRE(remaps.size() == 1);
    CHECK(remaps[0].from == TestGuid(2));
    CHECK(remaps[0].to != TestGuid(2));
    const auto texts = GuidTexts(file);
    CHECK(texts[0] == TestGuid(1).ToString());
    CHECK(texts[1] == remaps[0].to.ToString());
    CHECK(texts[2] == TestGuid(3).ToString());
    for (size_t index = 0; index < file_ids.size(); ++index)
    {
        CHECK(file.documents[index].file_id == file_ids[index]);
    }
}

TEST_CASE("scene guid remap: the result depends on the guid and the load index")
{
    const auto remap = [](uint32_t load_index) {
        SceneFileData file = MakeFile();
        const auto remaps = RemapSceneGuids(
            file, [](const Guid& guid) { return guid == TestGuid(1) || guid == TestGuid(2); }, load_index);
        REQUIRE(remaps.size() == 2);
        return std::array<Guid, 2>{remaps[0].to, remaps[1].to};
    };
    const auto first = remap(1);
    const auto again = remap(1);
    const auto next = remap(2);
    CHECK(first == again);
    CHECK(first[0] != next[0]);
    CHECK(first[1] != next[1]);
    CHECK(first[0] != first[1]);
}

TEST_CASE("scene guid remap: a clash is retried")
{
    const auto is_first = [](const Guid& guid) { return guid == TestGuid(1); };
    SceneFileData probe = MakeFile();
    const auto probed = RemapSceneGuids(probe, is_first, 1);
    REQUIRE(probed.size() == 1);
    const Guid clash = probed[0].to;

    std::array<Guid, 2> results;
    SUBCASE("a living entity has the guid")
    {
        for (Guid& result : results)
        {
            SceneFileData file = MakeFile();
            const auto remaps =
                RemapSceneGuids(file, [&](const Guid& guid) { return is_first(guid) || guid == clash; }, 1);
            REQUIRE(remaps.size() == 1);
            result = remaps[0].to;
        }
    }
    SUBCASE("another entity in the file has the guid")
    {
        for (Guid& result : results)
        {
            SceneFileData file = MakeFile();
            GameObjects(file)[2].get().entity_guid = clash.ToString();
            const auto remaps = RemapSceneGuids(file, is_first, 1);
            REQUIRE(remaps.size() == 1);
            result = remaps[0].to;
        }
    }
    CHECK(results[0] != clash);
    CHECK(results[0] != TestGuid(1));
    CHECK(results[0] == results[1]);
}

TEST_CASE("scene guid remap: a malformed guid is left to BuildWorld")
{
    SceneFileData file = MakeFile();
    SUBCASE("no guid")
    {
        GameObjects(file)[1].get().entity_guid = std::nullopt;
    }
    SUBCASE("not a guid")
    {
        GameObjects(file)[1].get().entity_guid = "nope";
    }
    CheckLeftToBuildWorld(file, [](const Guid& guid) { return guid == TestGuid(1); });
}

TEST_CASE("scene guid remap: duplicates in the file are left to BuildWorld")
{
    SceneFileData file = MakeFile();
    GameObjects(file)[1].get().entity_guid = TestGuid(1).ToString();
    REQUIRE(GameObjects(file)[0].get().file_id != GameObjects(file)[1].get().file_id);
    SUBCASE("the guid is taken")
    {
        CheckLeftToBuildWorld(file, [](const Guid& guid) { return guid == TestGuid(1); });
    }
    SUBCASE("the guid is free")
    {
        CheckLeftToBuildWorld(file, [](const Guid&) { return false; });
    }
}

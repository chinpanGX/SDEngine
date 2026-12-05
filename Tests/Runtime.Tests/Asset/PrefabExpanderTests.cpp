#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/PrefabExpander.h"
#include "Asset/SceneFile.h"
#include "Core/Guid.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/Transform.h"

using SDEngine::Guid;
using SDEngine::Asset::ParseSceneYaml;
using SDEngine::Asset::PrefabEntityGuid;
using SDEngine::Asset::PrefabTextSource;
using SDEngine::Asset::SceneDocumentData;
using SDEngine::Asset::SceneFileData;
using SDEngine::Scene::EntityInfo;
using SDEngine::Scene::LoadSceneYaml;
using SDEngine::Scene::Scene;
using SDEngine::Scene::Transform;

namespace
{
    constexpr std::string_view BOX_GUID = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";
    constexpr std::string_view GROUND_GUID = "0000000000000002000000000000012c";

    // Prefab の中の fileID（GameObject は GUID の下位 64 bit）と、シーンのインスタンスの fileID。
    constexpr int64_t BOX_FILE_ID = 100;
    constexpr int64_t LID_FILE_ID = 200;
    constexpr int64_t PLAIN_INSTANCE = 1001;
    constexpr int64_t MOVED_INSTANCE = 1002;

    constexpr std::string_view HEADER = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";

    // 根の Box（原点）と、子の Lid（y = 1）。
    constexpr std::string_view BOX_PREFAB_YAML = "--- !u!1 &100\n"
                                                 "GameObject:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_EntityGuid: 00000000000000010000000000000064\n"
                                                 "  m_Name: \"Box\"\n"
                                                 "  m_IsActive: 1\n"
                                                 "  m_TagString: \"Untagged\"\n"
                                                 "  m_Layer: 0\n"
                                                 "  m_StaticEditorFlags: 0\n"
                                                 "  m_Component:\n"
                                                 "  - component: {fileID: 500}\n"
                                                 "--- !u!4 &500\n"
                                                 "Transform:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_GameObject: {fileID: 100}\n"
                                                 "  m_LocalPosition: {x: 0, y: 0, z: 0}\n"
                                                 "  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                                                 "  m_LocalScale: {x: 1, y: 1, z: 1}\n"
                                                 "  m_Children:\n"
                                                 "  - {fileID: 501}\n"
                                                 "  m_Father: {fileID: 0}\n"
                                                 "--- !u!1 &200\n"
                                                 "GameObject:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_EntityGuid: 000000000000000100000000000000c8\n"
                                                 "  m_Name: \"Lid\"\n"
                                                 "  m_IsActive: 1\n"
                                                 "  m_TagString: \"Untagged\"\n"
                                                 "  m_Layer: 0\n"
                                                 "  m_StaticEditorFlags: 0\n"
                                                 "  m_Component:\n"
                                                 "  - component: {fileID: 501}\n"
                                                 "--- !u!4 &501\n"
                                                 "Transform:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_GameObject: {fileID: 200}\n"
                                                 "  m_LocalPosition: {x: 0, y: 1, z: 0}\n"
                                                 "  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                                                 "  m_LocalScale: {x: 1, y: 1, z: 1}\n"
                                                 "  m_Father: {fileID: 500}\n";

    // Ground と、その子（fileID 700 は、インスタンスの根の Transform の stripped）。
    constexpr std::string_view GROUND_YAML = "--- !u!1 &300\n"
                                             "GameObject:\n"
                                             "  serializedVersion: 1\n"
                                             "  m_EntityGuid: 0000000000000002000000000000012c\n"
                                             "  m_Name: \"Ground\"\n"
                                             "  m_IsActive: 1\n"
                                             "  m_TagString: \"Untagged\"\n"
                                             "  m_Layer: 0\n"
                                             "  m_StaticEditorFlags: 0\n"
                                             "  m_Component:\n"
                                             "  - component: {fileID: 600}\n"
                                             "--- !u!4 &600\n"
                                             "Transform:\n"
                                             "  serializedVersion: 1\n"
                                             "  m_GameObject: {fileID: 300}\n"
                                             "  m_LocalPosition: {x: 0, y: 0, z: 0}\n"
                                             "  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                                             "  m_LocalScale: {x: 1, y: 1, z: 1}\n"
                                             "  m_Children:\n"
                                             "  - {fileID: 700}\n"
                                             "  m_Father: {fileID: 0}\n";

    std::string Instance(int64_t file_id, int64_t parent, std::string_view guid, std::string_view modifications)
    {
        std::string text = "--- !u!1001 &" + std::to_string(file_id) + "\n";
        text += "PrefabInstance:\n  serializedVersion: 2\n  m_Modification:\n    serializedVersion: 3\n";
        text += "    m_TransformParent: {fileID: " + std::to_string(parent) + "}\n";
        text += "    m_Modifications:";
        text += modifications.empty() ? " []\n" : "\n";
        text += modifications;
        text += "    m_RemovedComponents: []\n    m_RemovedGameObjects: []\n";
        text += "    m_AddedGameObjects: []\n    m_AddedComponents: []\n";
        text += "  m_SourcePrefab: {fileID: 100100000, guid: ";
        text += guid;
        text += ", type: 3}\n";
        return text;
    }

    // インスタンスの根の Transform（Prefab の中の fileID 500）を指す stripped。
    std::string StrippedRootTransform(int64_t file_id, int64_t instance, std::string_view guid)
    {
        std::string text = "--- !u!4 &" + std::to_string(file_id) + " stripped\nTransform:\n";
        text += "  m_CorrespondingSourceObject: {fileID: 500, guid: ";
        text += guid;
        text += ", type: 3}\n  m_PrefabInstance: {fileID: " + std::to_string(instance) + "}\n";
        text += "  m_PrefabAsset: {fileID: 0}\n";
        return text;
    }

    // インスタンスが 2 つ。1 つ目は上書き無しで根に置く。2 つ目は Ground の子で、位置の x を 3 にする。
    std::string TwoInstancesSceneYaml()
    {
        std::string text(HEADER);
        text += GROUND_YAML;
        text += Instance(PLAIN_INSTANCE, 0, BOX_GUID, "");
        text += Instance(MOVED_INSTANCE, 600, BOX_GUID,
                         "    - target: {fileID: 500, guid: aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb, type: 3}\n"
                         "      propertyPath: m_LocalPosition.x\n"
                         "      value: 3\n"
                         "      objectReference: {fileID: 0}\n");
        text += StrippedRootTransform(700, MOVED_INSTANCE, BOX_GUID);
        return text;
    }

    // 元の Prefab が GUID の表に無いインスタンスを、Ground の子に置く。
    std::string MissingPrefabSceneYaml()
    {
        constexpr std::string_view UNKNOWN_GUID = "ccccccccccccccccdddddddddddddddd";
        std::string text(HEADER);
        text += GROUND_YAML;
        text += Instance(PLAIN_INSTANCE, 600, UNKNOWN_GUID, "");
        text += StrippedRootTransform(700, PLAIN_INSTANCE, UNKNOWN_GUID);
        return text;
    }

    PrefabTextSource BoxSource()
    {
        return [](std::string_view guid) -> std::optional<std::string> {
            if (guid != BOX_GUID)
            {
                return std::nullopt;
            }
            return std::string(HEADER) + std::string(BOX_PREFAB_YAML);
        };
    }

    PrefabTextSource EmptySource()
    {
        return [](std::string_view) -> std::optional<std::string> { return std::nullopt; };
    }

    bool HasName(const SceneDocumentData& document, std::string_view name)
    {
        const std::string quoted = "m_Name: \"" + std::string(name) + "\"\n";
        const std::string plain = "m_Name: " + std::string(name) + "\n";
        return document.class_id == 1 &&
               (document.fields_yaml.contains(quoted) || document.fields_yaml.contains(plain));
    }

    int CountEntities(const SceneFileData& file, std::string_view name)
    {
        int count = 0;
        for (const SceneDocumentData& document : file.documents)
        {
            count += HasName(document, name) ? 1 : 0;
        }
        return count;
    }

    std::vector<std::string> EntityIds(const SceneFileData& file)
    {
        std::vector<std::string> ids;
        for (const SceneDocumentData& document : file.documents)
        {
            if (document.class_id == 1)
            {
                ids.push_back(document.entity_guid.value_or(std::string()));
            }
        }
        return ids;
    }

    constexpr std::string_view SHELF_GUID = "ccccccccccccccccdddddddddddddddd";
    constexpr int64_t SHELF_FILE_ID = 400;
    constexpr int64_t INNER_INSTANCE = 900;

    // 根の Shelf と、その子に置いた Box の Prefab のインスタンス（fileID 810 は、その根の Transform の stripped）。
    std::string ShelfPrefabYaml()
    {
        std::string text(HEADER);
        text += "--- !u!1 &400\n"
                "GameObject:\n"
                "  serializedVersion: 1\n"
                "  m_EntityGuid: 00000000000000030000000000000190\n"
                "  m_Name: \"Shelf\"\n"
                "  m_IsActive: 1\n"
                "  m_TagString: \"Untagged\"\n"
                "  m_Layer: 0\n"
                "  m_StaticEditorFlags: 0\n"
                "  m_Component:\n"
                "  - component: {fileID: 800}\n"
                "--- !u!4 &800\n"
                "Transform:\n"
                "  serializedVersion: 1\n"
                "  m_GameObject: {fileID: 400}\n"
                "  m_LocalPosition: {x: 0, y: 0, z: 0}\n"
                "  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                "  m_LocalScale: {x: 1, y: 1, z: 1}\n"
                "  m_Children:\n"
                "  - {fileID: 810}\n"
                "  m_Father: {fileID: 0}\n";
        text += Instance(INNER_INSTANCE, 800, BOX_GUID, "");
        text += StrippedRootTransform(810, INNER_INSTANCE, BOX_GUID);
        return text;
    }

    PrefabTextSource ShelfSource()
    {
        return [](std::string_view guid) -> std::optional<std::string> {
            if (guid == SHELF_GUID)
            {
                return ShelfPrefabYaml();
            }
            if (guid == BOX_GUID)
            {
                return std::string(HEADER) + std::string(BOX_PREFAB_YAML);
            }
            return std::nullopt;
        };
    }

    constexpr std::string_view VARIANT_GUID = "eeeeeeeeeeeeeeeeffffffffffffffff";

    // Box の Variant。中身は Box の Prefab のインスタンス 1 つ（根ごと）で、根の大きさの x を 2 にする上書きだけを持つ。
    PrefabTextSource VariantSource()
    {
        return [](std::string_view guid) -> std::optional<std::string> {
            if (guid == VARIANT_GUID)
            {
                return std::string(HEADER) +
                       Instance(INNER_INSTANCE, 0, BOX_GUID,
                                "    - target: {fileID: 500, guid: aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb, type: 3}\n"
                                "      propertyPath: m_LocalScale.x\n"
                                "      value: 2\n"
                                "      objectReference: {fileID: 0}\n");
            }
            return BoxSource()(guid);
        };
    }

    // GUID の下位 64 bit（展開したエンティティが、外の Prefab の中で持つ GameObject の fileID）。
    int64_t LowBits(const Guid& guid)
    {
        return static_cast<int64_t>(std::stoull(guid.ToString().substr(16), nullptr, 16));
    }
}

TEST_SUITE("Asset")
{
    TEST_CASE("Prefab instances are expanded with overrides")
    {
        const std::string text = TwoInstancesSceneYaml();
        const auto file = ParseSceneYaml(text, BoxSource());
        REQUIRE(file);
        CHECK(CountEntities(*file, "Box") == 2);
        CHECK(CountEntities(*file, "Lid") == 2);
        for (const SceneDocumentData& document : file->documents)
        {
            CHECK_FALSE(document.stripped);
            CHECK(document.class_id != 1001);
        }

        // ワールドまで作り、名前、親子、上書きした値と上書きしない値を見る。
        Scene scene;
        REQUIRE(LoadSceneYaml(scene, text, BoxSource()));
        CHECK(scene.GetEntityCount() == 5);
        const auto plain_box = scene.FindEntity(PrefabEntityGuid(PLAIN_INSTANCE, BOX_FILE_ID));
        const auto plain_lid = scene.FindEntity(PrefabEntityGuid(PLAIN_INSTANCE, LID_FILE_ID));
        const auto moved_box = scene.FindEntity(PrefabEntityGuid(MOVED_INSTANCE, BOX_FILE_ID));
        const auto moved_lid = scene.FindEntity(PrefabEntityGuid(MOVED_INSTANCE, LID_FILE_ID));
        REQUIRE((plain_box && plain_lid && moved_box && moved_lid));

        CHECK(plain_box->Get<EntityInfo>().name == "Box");
        CHECK(moved_box->Get<EntityInfo>().name == "Box");
        CHECK(plain_lid->Get<EntityInfo>().name == "Lid");
        CHECK(moved_lid->Get<EntityInfo>().name == "Lid");

        CHECK_FALSE(plain_box->Has<SDEngine::Scene::Parent>());
        CHECK(moved_box->Get<SDEngine::Scene::Parent>().parent == *Guid::Parse(GROUND_GUID));
        CHECK(plain_lid->Get<SDEngine::Scene::Parent>().parent == PrefabEntityGuid(PLAIN_INSTANCE, BOX_FILE_ID));
        CHECK(moved_lid->Get<SDEngine::Scene::Parent>().parent == PrefabEntityGuid(MOVED_INSTANCE, BOX_FILE_ID));

        // 上書きしない。
        CHECK(plain_box->Get<Transform>().local_position.x == 0.0f);
        // 上書きした（x だけ。ほかの要素と子は Prefab のまま）。
        CHECK(moved_box->Get<Transform>().local_position.x == 3.0f);
        CHECK(moved_box->Get<Transform>().local_position.y == 0.0f);
        CHECK(moved_lid->Get<Transform>().local_position.x == 0.0f);
        CHECK(moved_lid->Get<Transform>().local_position.y == 1.0f);
    }

    TEST_CASE("Expanded prefab entity ids are the same on every load")
    {
        const std::string text = TwoInstancesSceneYaml();
        const auto first = ParseSceneYaml(text, BoxSource());
        const auto second = ParseSceneYaml(text, BoxSource());
        REQUIRE((first && second));
        const std::vector<std::string> ids = EntityIds(*first);
        CHECK(ids.size() == 5);
        CHECK(ids == EntityIds(*second));
        // インスタンスが違えば ID も違う。
        CHECK(PrefabEntityGuid(PLAIN_INSTANCE, BOX_FILE_ID) != PrefabEntityGuid(MOVED_INSTANCE, BOX_FILE_ID));
        CHECK(std::ranges::contains(ids, PrefabEntityGuid(PLAIN_INSTANCE, BOX_FILE_ID).ToString()));
    }

    TEST_CASE("Missing prefab does not stop loading")
    {
        const std::string text = MissingPrefabSceneYaml();
        const auto file = ParseSceneYaml(text, EmptySource());
        REQUIRE(file);
        CHECK(CountEntities(*file, "Ground") == 1);
        CHECK(CountEntities(*file, "Missing Prefab") == 1);

        Scene scene;
        REQUIRE(LoadSceneYaml(scene, text, EmptySource()));
        CHECK(scene.GetEntityCount() == 2);
        const auto missing = scene.FindEntity(PrefabEntityGuid(PLAIN_INSTANCE, 0));
        REQUIRE(missing);
        CHECK(missing->Get<SDEngine::Scene::Parent>().parent == *Guid::Parse(GROUND_GUID));
    }

    TEST_CASE("Prefab that contains itself becomes a missing prefab")
    {
        // Prefab の中に、自分を指すインスタンスがある。たどり続けずに「Missing Prefab」にする。
        const PrefabTextSource source = [](std::string_view) -> std::optional<std::string> {
            return std::string(HEADER) + std::string(BOX_PREFAB_YAML) + Instance(900, 0, BOX_GUID, "");
        };
        std::string text(HEADER);
        text += Instance(PLAIN_INSTANCE, 0, BOX_GUID, "");
        const auto file = ParseSceneYaml(text, source);
        REQUIRE(file);
        CHECK(CountEntities(*file, "Box") == 1);
        CHECK(CountEntities(*file, "Missing Prefab") == 1);
    }

    TEST_CASE("Nested prefab instances are expanded")
    {
        // シーンには Shelf のインスタンスだけがある。Shelf の Prefab が、中に Box の Prefab のインスタンスを持つ。
        std::string text(HEADER);
        text += Instance(PLAIN_INSTANCE, 0, SHELF_GUID, "");
        const auto file = ParseSceneYaml(text, ShelfSource());
        REQUIRE(file);
        CHECK(CountEntities(*file, "Shelf") == 1);
        CHECK(CountEntities(*file, "Box") == 1);
        CHECK(CountEntities(*file, "Lid") == 1);
        CHECK(CountEntities(*file, "Missing Prefab") == 0);
        for (const SceneDocumentData& document : file->documents)
        {
            CHECK_FALSE(document.stripped);
            CHECK(document.class_id != 1001);
        }

        // 中の Prefab のエンティティは、中のインスタンスで展開した ID を、外のインスタンスでもう一度展開した ID
        // になる。
        Scene scene;
        REQUIRE(LoadSceneYaml(scene, text, ShelfSource()));
        CHECK(scene.GetEntityCount() == 3);
        const Guid shelf_guid = PrefabEntityGuid(PLAIN_INSTANCE, SHELF_FILE_ID);
        const Guid box_guid = PrefabEntityGuid(PLAIN_INSTANCE, LowBits(PrefabEntityGuid(INNER_INSTANCE, BOX_FILE_ID)));
        const Guid lid_guid = PrefabEntityGuid(PLAIN_INSTANCE, LowBits(PrefabEntityGuid(INNER_INSTANCE, LID_FILE_ID)));
        const auto shelf = scene.FindEntity(shelf_guid);
        const auto box = scene.FindEntity(box_guid);
        const auto lid = scene.FindEntity(lid_guid);
        REQUIRE((shelf && box && lid));
        CHECK(shelf->Get<EntityInfo>().name == "Shelf");
        CHECK(box->Get<EntityInfo>().name == "Box");
        CHECK(lid->Get<EntityInfo>().name == "Lid");
        CHECK_FALSE(shelf->Has<SDEngine::Scene::Parent>());
        CHECK(box->Get<SDEngine::Scene::Parent>().parent == shelf_guid);
        CHECK(lid->Get<SDEngine::Scene::Parent>().parent == box_guid);
        CHECK(lid->Get<Transform>().local_position.y == 1.0f);
    }

    TEST_CASE("Prefab Variant instances get the overrides of the variant")
    {
        // シーンには Variant のインスタンスだけがある。Variant のファイルには GameObject が無く、元の Prefab をたどる。
        std::string text(HEADER);
        text += Instance(PLAIN_INSTANCE, 0, VARIANT_GUID, "");
        const auto file = ParseSceneYaml(text, VariantSource());
        REQUIRE(file);
        CHECK(CountEntities(*file, "Box") == 1);
        CHECK(CountEntities(*file, "Lid") == 1);
        CHECK(CountEntities(*file, "Missing Prefab") == 0);

        Scene scene;
        REQUIRE(LoadSceneYaml(scene, text, VariantSource()));
        CHECK(scene.GetEntityCount() == 2);
        const Guid box_guid = PrefabEntityGuid(PLAIN_INSTANCE, LowBits(PrefabEntityGuid(INNER_INSTANCE, BOX_FILE_ID)));
        const auto box = scene.FindEntity(box_guid);
        const auto lid =
            scene.FindEntity(PrefabEntityGuid(PLAIN_INSTANCE, LowBits(PrefabEntityGuid(INNER_INSTANCE, LID_FILE_ID))));
        REQUIRE((box && lid));
        CHECK(box->Get<EntityInfo>().name == "Box");
        CHECK_FALSE(box->Has<SDEngine::Scene::Parent>());
        CHECK(lid->Get<SDEngine::Scene::Parent>().parent == box_guid);
        // Variant が上書きした値。
        CHECK(box->Get<Transform>().local_scale.x == 2.0f);
        // 上書きしていない値は、元の Prefab のまま。
        CHECK(box->Get<Transform>().local_scale.y == 1.0f);
        CHECK(lid->Get<Transform>().local_scale.x == 1.0f);
        CHECK(lid->Get<Transform>().local_position.y == 1.0f);
    }
}

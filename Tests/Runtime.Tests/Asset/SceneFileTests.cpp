#include <ostream>
#include <string>

#include <doctest/doctest.h>

#include "Asset/SceneFile.h"

using SDEngine::Asset::EmitSceneYaml;
using SDEngine::Asset::ParseSceneYaml;
using SDEngine::Asset::SceneDocumentData;
using SDEngine::Asset::SceneFileData;

TEST_CASE("ParseSceneYaml reads the headers, the anchors and the structural keys of every document")
{
    const std::string text =
        "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n"
        "--- !u!1 &-42\nGameObject:\n  serializedVersion: 1\n  m_EntityGuid: 0123456789abcdef0123456789abcdef\n"
        "  m_Name: \"Root\"\n  m_StaticEditorFlags: 4294967295\n  m_Component:\n  - component: {fileID: 7}\n"
        "--- !u!4 &7\nTransform:\n  serializedVersion: 1\n  m_GameObject: {fileID: -42}\n"
        "  m_LocalPosition: {x: 1, y: 2, z: 3}\n  m_Children: []\n  m_Father: {fileID: 0}\n";

    const auto file = ParseSceneYaml(text);

    INFO((file.has_value() ? std::string() : file.error().message));
    REQUIRE(file.has_value());
    REQUIRE(file->documents.size() == 2);
    const SceneDocumentData& game_object = file->documents[0];
    CHECK(game_object.line == 3);
    CHECK(game_object.class_id == 1);
    CHECK(game_object.file_id == -42);
    CHECK(game_object.top_key == "GameObject");
    CHECK(game_object.serialized_version == 1);
    CHECK(game_object.entity_guid == "0123456789abcdef0123456789abcdef");
    CHECK(game_object.static_editor_flags == 4294967295LL);
    REQUIRE(game_object.components.has_value());
    CHECK(game_object.components->size() == 1);
    CHECK(game_object.fields_yaml.find("m_Name") != std::string::npos);
    CHECK(game_object.fields_yaml.find("m_Component") == std::string::npos);

    const SceneDocumentData& transform = file->documents[1];
    CHECK(transform.class_id == 4);
    CHECK(transform.file_id == 7);
    CHECK(transform.game_object == -42);
    CHECK(transform.father == 0);
    REQUIRE(transform.children.has_value());
    CHECK(transform.children->empty());
    CHECK(transform.fields_yaml.find("m_LocalPosition") != std::string::npos);
}

TEST_CASE("ParseSceneYaml accepts CRLF and an empty file")
{
    CHECK(ParseSceneYaml("").value().documents.empty());
    CHECK(ParseSceneYaml("%YAML 1.1\r\n").value().documents.empty());
    const auto file =
        ParseSceneYaml("--- !u!4 &1\r\nTransform:\r\n  serializedVersion: 1\r\n  m_Father: {fileID: 0}\r\n");
    REQUIRE(file.has_value());
    CHECK(file->documents.size() == 1);
}

TEST_CASE("ParseSceneYaml reports the line of a broken document")
{
    SUBCASE("a separator without an anchor")
    {
        const auto file = ParseSceneYaml("--- !u!1\nGameObject:\n  serializedVersion: 1\n");
        REQUIRE_FALSE(file.has_value());
        CHECK(file.error().line == 1);
    }
    SUBCASE("a line before the first document")
    {
        const auto file = ParseSceneYaml("hello\n");
        REQUIRE_FALSE(file.has_value());
        CHECK(file.error().line == 1);
    }
    SUBCASE("a document that is not valid YAML")
    {
        const auto file = ParseSceneYaml("--- !u!1 &1\nGameObject:\n  m_List: [1, 2\n  m_Map: {\n");
        REQUIRE_FALSE(file.has_value());
        CHECK(file.error().line == 1);
    }
    SUBCASE("a document without serializedVersion")
    {
        const auto file = ParseSceneYaml("--- !u!1 &1\nGameObject:\n  m_Name: x\n");
        REQUIRE_FALSE(file.has_value());
        CHECK(file.error().line == 1);
    }
    SUBCASE("a structural key in the wrong shape")
    {
        const auto file = ParseSceneYaml("--- !u!4 &1\nTransform:\n  serializedVersion: 1\n  m_Father: 3\n");
        REQUIRE_FALSE(file.has_value());
        CHECK(file.error().line == 1);
    }
}

TEST_CASE("EmitSceneYaml writes the keys in a fixed order with the Unity layout")
{
    SceneFileData file;
    SceneDocumentData game_object;
    game_object.class_id = 1;
    game_object.file_id = 5;
    game_object.top_key = "GameObject";
    game_object.serialized_version = 1;
    game_object.entity_guid = "0123456789abcdef0123456789abcdef";
    game_object.fields_yaml = "m_Name: \"A\"\nm_Layer: 0\n";
    game_object.static_editor_flags = 0;
    game_object.components = std::vector<int64_t>{6};
    file.documents.push_back(game_object);

    SceneDocumentData script;
    script.class_id = 114;
    script.file_id = 6;
    script.top_key = "MonoBehaviour";
    script.serialized_version = 2;
    script.game_object = 5;
    script.type_name = "TestLamp";
    script.fields_yaml = "m_Count: 3\n";
    script.children = std::vector<int64_t>{8, 9};
    script.father = 0;
    file.documents.push_back(script);

    CHECK(EmitSceneYaml(file) ==
          "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n"
          "--- !u!1 &5\nGameObject:\n  serializedVersion: 1\n  m_EntityGuid: 0123456789abcdef0123456789abcdef\n"
          "  m_Name: \"A\"\n  m_Layer: 0\n  m_StaticEditorFlags: 0\n  m_Component:\n  - component: {fileID: 6}\n"
          "--- !u!114 &6\nMonoBehaviour:\n  serializedVersion: 2\n  m_GameObject: {fileID: 5}\n"
          "  m_TypeName: \"TestLamp\"\n  m_Count: 3\n  m_Children:\n  - {fileID: 8}\n  - {fileID: 9}\n"
          "  m_Father: {fileID: 0}\n");
}

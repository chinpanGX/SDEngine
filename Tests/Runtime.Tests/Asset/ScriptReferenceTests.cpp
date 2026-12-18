#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include <Windows.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Asset/PrefabExpander.h"
#include "Asset/SceneFile.h"
#include "Common/TestFiles.h"
#include "Core/Guid.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"

namespace
{
    constexpr std::string_view HEADER_GUID = "0123456789abcdef0123456789abcdef";
    constexpr std::string_view TYPE_NAME_LINE = "  m_TypeName: \"FixtureComponent\"\n";
    constexpr std::string_view SCRIPT_LINE =
        "  m_Script: {fileID: 11500000, guid: 0123456789abcdef0123456789abcdef, type: 3}\n";

    const SDEngine::Guid ENTITY_GUID = *SDEngine::Guid::Parse("00000000000000000000000000000001");

    void WriteFile(const std::filesystem::path& path, std::string_view text)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }

    // スクリプトの型（DLL の中にある FixtureComponent）の操作。型は、名前でだけ扱う。
    const SDEngine::Scene::ComponentOps& FixtureOps()
    {
        static const HMODULE module = LoadLibraryA("ScriptFixture.dll");
        REQUIRE(module != nullptr);
        const auto found = SDEngine::Scene::ComponentRegistry::Get().Find("FixtureComponent");
        REQUIRE(found.has_value());
        return found->get();
    }

    // FixtureComponent を持つエンティティ 1 つのシーンを、エディタが保存する形（.h の GUID で指す形）にした文字列。
    std::string SceneTextWithScriptReference(const nlohmann::json& value)
    {
        SDEngine::Scene::Scene scene;
        const auto entity = scene.CreateEntity(ENTITY_GUID);
        REQUIRE(entity.has_value());
        entity->Add(SDEngine::Scene::EntityInfo{.name = "scripted"});
        entity->Add(SDEngine::Scene::Transform{});
        REQUIRE(FixtureOps().AddFromJson(*entity, value).has_value());

        auto text = SDEngine::Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        const size_t position = text->find(TYPE_NAME_LINE);
        REQUIRE(position != std::string::npos);
        text->replace(position, TYPE_NAME_LINE.size(), SCRIPT_LINE);
        return *text;
    }
}

TEST_CASE("ScriptReference: a scene that points at a script by m_Script gets the component with the values of the file")
{
    const SDEngine::Scene::ComponentOps& operations = FixtureOps();
    const nlohmann::json value = {{"speed", 4.25f}, {"count", 9}, {"label", "from file"}};
    const std::string text = SceneTextWithScriptReference(value);

    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root / "Assets/Scripts/FixtureComponent.h", "struct FixtureComponent {};\n");
    WriteFile(root / "Assets/Scripts/FixtureComponent.h.meta",
              "fileFormatVersion: 2\nguid: " + std::string(HEADER_GUID) + "\nDefaultImporter:\n  userData: \"\"\n");
    // 型を宣言する .h でないファイルの GUID は、型に結び付けない。
    WriteFile(root / "Assets/Scripts/FixtureComponent.cpp", "x");
    WriteFile(root / "Assets/Scripts/FixtureComponent.cpp.meta",
              "fileFormatVersion: 2\nguid: 11111111111111111111111111111111\nDefaultImporter:\n  userData: \"\"\n");
    SDEngine::Asset::AssetRegistry registry;
    registry.Scan(root);
    const SDEngine::Asset::ScriptTypeSource scripts = SDEngine::Asset::MakeScriptTypeSource(registry);

    CHECK(scripts(HEADER_GUID) == "FixtureComponent");
    CHECK_FALSE(scripts("11111111111111111111111111111111").has_value());
    CHECK_FALSE(scripts("22222222222222222222222222222222").has_value());

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, text, {}, scripts);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto entity = loaded.FindEntity(ENTITY_GUID);
    REQUIRE(entity.has_value());
    REQUIRE(operations.Has(*entity));
    CHECK(operations.ToJson(*entity) == value);

    std::filesystem::remove_all(root);
}

TEST_CASE("ScriptReference: m_Script is read as the guid of the header and written back in the same form")
{
    const std::string text = SceneTextWithScriptReference({{"speed", 2.5f}, {"count", 7}, {"label", "kept"}});

    const auto file = SDEngine::Asset::ParseSceneYaml(text);
    REQUIRE(file.has_value());
    bool found = false;
    for (const SDEngine::Asset::SceneDocumentData& document : file->documents)
    {
        if (document.script_guid)
        {
            found = true;
            CHECK(*document.script_guid == HEADER_GUID);
            CHECK_FALSE(document.type_name.has_value());
        }
    }
    CHECK(found);
    CHECK(SDEngine::Asset::EmitSceneYaml(*file).find(SCRIPT_LINE) != std::string::npos);
}

TEST_CASE("ScriptReference: a script whose header is not in the table is dropped without failing the load")
{
    const SDEngine::Scene::ComponentOps& operations = FixtureOps();
    const std::string text = SceneTextWithScriptReference({{"speed", 2.5f}, {"count", 7}, {"label", "lost"}});

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, text);
    REQUIRE(result.has_value());
    const auto entity = loaded.FindEntity(ENTITY_GUID);
    REQUIRE(entity.has_value());
    CHECK_FALSE(operations.Has(*entity));
}

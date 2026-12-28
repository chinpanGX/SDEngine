#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/BuildSceneListFile.h"
#include "Common/TestData.h"

namespace
{
    using SDEngine::Asset::AssetGuid;
    using SDEngine::Asset::BuildScene;
    using SDEngine::Asset::BuildSceneList;

    constexpr std::string_view LIST_ASSET = "Assets/Settings/EditorBuildSettings.asset";

    // エディタのテスト（EditorBuildSettingsTests）と同じ見本。3 行目と 4 行目は、名前が同じになる組。
    BuildSceneList Known()
    {
        auto loaded =
            SDEngine::Asset::LoadBuildSceneListFile(SDEngine::Tests::TestDataPath("EditorBuildSettings/known.asset"));
        REQUIRE(loaded.has_value());
        return *loaded;
    }

    std::string Asset(std::string_view scenes)
    {
        return "%YAML 1.1\n--- !u!1045 &1\nEditorBuildSettings:\n  serializedVersion: 2\n" + std::string(scenes);
    }

    // 見つからなければ -1。
    int32_t IndexOf(const BuildSceneList& list, std::string_view name)
    {
        const auto match = list.FindByName(name);
        return match ? match->build_index : -1;
    }
}

TEST_CASE("build scene list file: reads what the editor writes")
{
    const std::vector<BuildScene> expected = {
        {.path = "Assets/Scenes/title.scene",
         .guid = *AssetGuid::Parse("a1000000000000000000000000000001"),
         .enabled = true},
        {.path = "Assets/Old/Stage1.scene",
         .guid = *AssetGuid::Parse("a1000000000000000000000000000002"),
         .enabled = false},
        {.path = "Assets/Scenes/Stage1.scene",
         .guid = *AssetGuid::Parse("a1000000000000000000000000000003"),
         .enabled = true},
        {.path = "Assets/Extra/stage1.scene",
         .guid = *AssetGuid::Parse("a1000000000000000000000000000004"),
         .enabled = true},
        {.path = "Assets/Scenes/last scene.scene",
         .guid = *AssetGuid::Parse("a1000000000000000000000000000005"),
         .enabled = true},
    };
    CHECK(Known().scenes == expected);
}

TEST_CASE("build scene list file: a missing list has no rows")
{
    for (const std::string_view scenes : {"", "  m_Scenes: \n", "  m_Scenes: []\n"})
    {
        CAPTURE(scenes);
        const auto loaded = SDEngine::Asset::LoadBuildSceneList(Asset(scenes));
        REQUIRE(loaded.has_value());
        CHECK(loaded->scenes.empty());
    }
}

TEST_CASE("build scene list file: broken text is an error")
{
    constexpr std::string_view GUID = "a1000000000000000000000000000001";
    const std::string guid(GUID);
    const std::vector<std::string> broken = {
        "--- !u!13 &1\nInputManager:\n  m_Axes: []\n",
        "[broken",
        Asset("  m_Scenes: [\n"),
        Asset("  m_Scenes:\n  - {enabled: 1, path: A, guid: xyz}\n"),
        Asset("  m_Scenes:\n  - {enabled: 1, path: A}\n"),
        Asset("  m_Scenes:\n  - {enabled: a, path: A, guid: " + guid + "}\n"),
        Asset("  m_Scenes: abc\n"),
        Asset("  m_Scenes: {}\n"),
        Asset("  m_Scenes:\n  - abc\n"),
        Asset("  m_Scenes:\n  - {enabled: [1], path: A, guid: " + guid + "}\n"),
        Asset("  m_Scenes:\n  - {enabled: 1, path: {a: 1}, guid: " + guid + "}\n"),
        Asset("  m_Scenes:\n  - {enabled: 1, path: A, guid: [a]}\n"),
    };
    for (const std::string& text : broken)
    {
        CAPTURE(text);
        const auto loaded = SDEngine::Asset::LoadBuildSceneList(text);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_FALSE(loaded.error().message.empty());
    }
}

TEST_CASE("build scene list: find by name")
{
    const BuildSceneList list = Known();
    CHECK(IndexOf(list, "title") == 0);
    CHECK(IndexOf(list, "TITLE") == 0);
    CHECK(IndexOf(list, "last scene") == 3);
}

TEST_CASE("build scene list: find by path")
{
    const BuildSceneList list = Known();
    CHECK(IndexOf(list, "Assets/Scenes/Stage1.scene") == 1);
    CHECK(IndexOf(list, "assets/scenes/STAGE1.SCENE") == 1);
    CHECK(IndexOf(list, "Assets/Extra/stage1.scene") == 2);
}

TEST_CASE("build scene list: find by index")
{
    const BuildSceneList list = Known();
    const std::vector<std::string> expected = {"Assets/Scenes/title.scene", "Assets/Scenes/Stage1.scene",
                                               "Assets/Extra/stage1.scene", "Assets/Scenes/last scene.scene"};
    for (int32_t index = 0; index < static_cast<int32_t>(expected.size()); ++index)
    {
        const auto match = list.FindByIndex(index);
        REQUIRE(match.has_value());
        CHECK(match->build_index == index);
        CHECK(match->path == expected[static_cast<size_t>(index)]);
    }
}

TEST_CASE("build scene list: first enabled row wins for the same name")
{
    const auto match = Known().FindByName("Stage1");
    REQUIRE(match.has_value());
    CHECK(match->build_index == 1);
    CHECK(match->path == "Assets/Scenes/Stage1.scene");
}

TEST_CASE("build scene list: partial forms are not found")
{
    const BuildSceneList list = Known();
    REQUIRE(IndexOf(list, "title") == 0);
    for (const std::string_view name : {"title.scene", "Assets/Scenes/title", "Scenes/title.scene", "0", ""})
    {
        CAPTURE(name);
        CHECK(IndexOf(list, name) == -1);
    }
}

TEST_CASE("build scene list: a row without a path keeps its number")
{
    const auto list = SDEngine::Asset::LoadBuildSceneList(
        Asset("  m_Scenes:\n"
              "  - enabled: 1\n    path: Assets/A.scene\n    guid: a1000000000000000000000000000001\n"
              "  - enabled: 1\n    guid: a1000000000000000000000000000002\n"
              "  - enabled: 1\n    path: Assets/B.scene\n    guid: a1000000000000000000000000000003\n"));
    REQUIRE(list.has_value());
    REQUIRE(list->scenes.size() == 3);

    const auto first = list->FindByIndex(0);
    REQUIRE(first.has_value());
    CHECK(first->path == "Assets/A.scene");
    CHECK_FALSE(list->FindByIndex(1).has_value());
    const auto third = list->FindByIndex(2);
    REQUIRE(third.has_value());
    CHECK(third->path == "Assets/B.scene");
    CHECK(IndexOf(*list, "B") == 2);
    CHECK(IndexOf(*list, "") == -1);
}

TEST_CASE("build scene list: errors name the value and the asset")
{
    const BuildSceneList list = Known();
    for (const std::string_view name : {"Assets/Old/Stage1.scene", "Boss"})
    {
        const auto match = list.FindByName(name);
        REQUIRE_FALSE(match.has_value());
        CHECK(match.error().contains(name));
        CHECK(match.error().contains(LIST_ASSET));
    }
    for (const int32_t index : {-1, 4})
    {
        const auto match = list.FindByIndex(index);
        REQUIRE_FALSE(match.has_value());
        CHECK(match.error().contains(std::to_string(index)));
        CHECK(match.error().contains(LIST_ASSET));
    }
}

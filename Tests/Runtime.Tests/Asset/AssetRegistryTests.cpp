#include <filesystem>
#include <fstream>
#include <string>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"

using SDEngine::Asset::AssetGuid;
using SDEngine::Asset::AssetRegistry;

namespace
{
    constexpr std::string_view GUID_A = "0123456789abcdef0123456789abcdef";
    constexpr std::string_view GUID_B = "11111111222222223333333344444444";

    void WriteFile(const std::filesystem::path& root, std::string_view relative, std::string_view content)
    {
        const std::filesystem::path path =
            root / std::filesystem::path(std::u8string(relative.begin(), relative.end()));
        std::filesystem::create_directories(path.parent_path());
        std::ofstream stream(path, std::ios::binary);
        stream << content;
    }

    void WriteMeta(const std::filesystem::path& root, std::string_view asset, std::string_view guid)
    {
        WriteFile(root, std::string(asset) + ".meta",
                  "fileFormatVersion: 2\nguid: " + std::string(guid) + "\nTextureImporter:\n  sRGBTexture: 1\n");
    }

    AssetGuid Guid(std::string_view text)
    {
        return *AssetGuid::Parse(text);
    }
}

TEST_CASE("AssetRegistry builds the table from every meta under Assets")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/Textures/Brick.png", "x");
    WriteMeta(root, "Assets/Textures/Brick.png", GUID_A);
    WriteFile(root, "Assets/Models/日本語/Sponza.gltf", "x");
    WriteMeta(root, "Assets/Models/日本語/Sponza.gltf", GUID_B);
    WriteFile(root, "Assets/Shaders/Common.hlsl", "x"); // 対象の外なので、.meta が無くても警告しない

    AssetRegistry registry;
    registry.Scan(root);

    CHECK(registry.GetCount() == 2);
    CHECK(registry.FindPath(Guid(GUID_A)) == "Assets/Textures/Brick.png");
    CHECK(registry.FindPath(Guid(GUID_B)) == "Assets/Models/日本語/Sponza.gltf");
    CHECK(registry.FindGuid("Assets/Textures/Brick.png") == Guid(GUID_A));
    CHECK_FALSE(registry.FindPath(Guid("00000000000000000000000000000001")).has_value());
    CHECK(registry.GetWarnings().empty());
    std::filesystem::remove_all(root);
}

TEST_CASE("AssetRegistry follows an external move done together with the meta after the table is built again")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/Textures/Brick.png", "x");
    WriteMeta(root, "Assets/Textures/Brick.png", GUID_A);
    AssetRegistry registry;
    registry.Scan(root);
    REQUIRE(registry.FindPath(Guid(GUID_A)) == "Assets/Textures/Brick.png");

    std::filesystem::create_directories(root / "Assets/Other");
    std::filesystem::rename(root / "Assets/Textures/Brick.png", root / "Assets/Other/Brick.png");
    std::filesystem::rename(root / "Assets/Textures/Brick.png.meta", root / "Assets/Other/Brick.png.meta");
    registry.Scan(root);

    CHECK(registry.GetCount() == 1);
    CHECK(registry.FindPath(Guid(GUID_A)) == "Assets/Other/Brick.png"); // GUID から引くパスが、新しい場所を指す
    CHECK_FALSE(registry.FindGuid("Assets/Textures/Brick.png").has_value());
    CHECK(registry.GetWarnings().empty());
    std::filesystem::remove_all(root);
}

TEST_CASE("AssetRegistry leaves an asset without a meta out of the table and warns")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/Textures/Brick.png", "x"); // .meta が無い（ランタイムは作らない）

    AssetRegistry registry;
    registry.Scan(root);

    CHECK(registry.GetCount() == 0);
    CHECK_FALSE(registry.FindGuid("Assets/Textures/Brick.png").has_value());
    REQUIRE(registry.GetWarnings().size() == 1);
    CHECK(registry.GetWarnings()[0].find("Assets/Textures/Brick.png") != std::string::npos);
    std::filesystem::remove_all(root);
}

TEST_CASE("AssetRegistry writes the warning to the log")
{
    std::vector<std::string> messages;
    const SDEngine::LogSinkHandle handle = SDEngine::AddLogSink([&messages](const SDEngine::LogEntry& entry) {
        if (entry.level == SDEngine::LogLevel::Warning)
        {
            messages.push_back(entry.message);
        }
    });
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/Brick.png", "x");

    AssetRegistry registry;
    registry.Scan(root);
    SDEngine::RemoveLogSink(handle);

    REQUIRE(messages.size() == 1);
    CHECK(messages[0].find("Assets/Brick.png") != std::string::npos);
    std::filesystem::remove_all(root);
}

TEST_CASE("AssetRegistry skips a meta that cannot be read and a second asset that has the same guid")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/A.png", "x");
    WriteMeta(root, "Assets/A.png", GUID_A);
    WriteFile(root, "Assets/B.png", "x");
    WriteMeta(root, "Assets/B.png", GUID_A); // コピーで GUID が重なった
    WriteFile(root, "Assets/C.png", "x");
    WriteFile(root, "Assets/C.png.meta", "guid: [broken");
    WriteFile(root, "Assets/D.png", "x");
    WriteMeta(root, "Assets/D.png", GUID_B);

    AssetRegistry registry;
    registry.Scan(root);

    CHECK(registry.GetCount() == 2);
    CHECK(registry.FindPath(Guid(GUID_A)) == "Assets/A.png"); // パスの順で先に見つけた方を残す
    CHECK(registry.FindPath(Guid(GUID_B)) == "Assets/D.png");
    CHECK_FALSE(registry.FindGuid("Assets/B.png").has_value());
    CHECK_FALSE(registry.FindGuid("Assets/C.png").has_value());
    CHECK(registry.GetWarnings().size() == 2);
    std::filesystem::remove_all(root);
}

TEST_CASE("AssetRegistry ignores a meta whose asset was moved away without it")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/Other/Brick.png", "x"); // 動かしたファイル（.meta は置き去りで、新しい場所には無い）
    WriteMeta(root, "Assets/Textures/Brick.png", GUID_A);

    AssetRegistry registry;
    registry.Scan(root);

    CHECK_FALSE(registry.FindPath(Guid(GUID_A)).has_value()); // 古い GUID は引けない
    CHECK(registry.GetCount() == 0);
    std::filesystem::remove_all(root);
}

TEST_CASE("AssetRegistry gives an empty table when there is no Assets folder")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();

    AssetRegistry registry;
    registry.Scan(root);

    CHECK(registry.GetCount() == 0);
    CHECK(registry.GetWarnings().empty());
    std::filesystem::remove_all(root);
}

// シーンと Profile が書く GUID の文字列で引く（D-VOL-11）
TEST_CASE("AssetRegistry finds the path from the text of a GUID and treats anything else as not found")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/Profiles/Sky.volumeprofile", "x");
    WriteMeta(root, "Assets/Profiles/Sky.volumeprofile", GUID_A);
    AssetRegistry registry;
    registry.Scan(root);

    CHECK(registry.FindPath(GUID_A) == "Assets/Profiles/Sky.volumeprofile");
    CHECK_FALSE(registry.FindPath("00000000000000000000000000000001").has_value());  // 表に無い GUID
    CHECK_FALSE(registry.FindPath("Assets/Profiles/Sky.volumeprofile").has_value()); // パスで保存した古い値
    CHECK_FALSE(registry.FindPath("0123456789ABCDEF0123456789ABCDEF").has_value());  // 大文字は GUID の表記でない
    CHECK_FALSE(registry.FindPath("").has_value());
    std::filesystem::remove_all(root);
}

TEST_CASE("AssetRegistry Rescan reflects an added, removed and moved meta and tells whether the table changed")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/A.png", "x");
    WriteMeta(root, "Assets/A.png", GUID_A);
    AssetRegistry registry;
    CHECK_FALSE(registry.Rescan()); // Scan の前は何もしない
    registry.Scan(root);
    CHECK_FALSE(registry.Rescan()); // 何も変わっていない

    WriteFile(root, "Assets/B.png", "x");
    WriteMeta(root, "Assets/B.png", GUID_B);
    CHECK(registry.Rescan());
    CHECK(registry.FindPath(Guid(GUID_B)) == "Assets/B.png");

    std::filesystem::create_directories(root / "Assets/Moved");
    std::filesystem::rename(root / "Assets/A.png", root / "Assets/Moved/A.png");
    std::filesystem::rename(root / "Assets/A.png.meta", root / "Assets/Moved/A.png.meta");
    CHECK(registry.Rescan());
    CHECK(registry.FindPath(Guid(GUID_A)) == "Assets/Moved/A.png");

    std::filesystem::remove(root / "Assets/B.png.meta");
    CHECK(registry.Rescan());
    CHECK_FALSE(registry.FindPath(Guid(GUID_B)).has_value());
    std::filesystem::remove_all(root);
}

TEST_CASE("AssetRegistry scans every folder of the given list and counts an overlapping file once")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    WriteFile(root, "Assets/Textures/Brick.png", "x");
    WriteMeta(root, "Assets/Textures/Brick.png", GUID_A);
    WriteFile(root, "Tests/Data/Material/Metal.png", "x");
    WriteMeta(root, "Tests/Data/Material/Metal.png", GUID_B);

    AssetRegistry registry;
    const std::vector<std::string> folders = {"Assets", "Tests/Data", "Tests/Data/Material", "Missing"};
    registry.Scan(root, folders);

    CHECK(registry.GetCount() == 2);
    CHECK(registry.FindPath(Guid(GUID_A)) == "Assets/Textures/Brick.png");
    CHECK(registry.FindPath(Guid(GUID_B)) == "Tests/Data/Material/Metal.png");
    CHECK(registry.GetWarnings().empty());

    // 同じ並びで作り直される。
    std::filesystem::remove(root / "Tests/Data/Material/Metal.png.meta");
    CHECK(registry.Rescan());
    CHECK(registry.GetCount() == 1);
    std::filesystem::remove_all(root);
}

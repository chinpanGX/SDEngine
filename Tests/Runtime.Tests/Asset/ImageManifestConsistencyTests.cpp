#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageManifest.h"
#include "Common/TestFiles.h"

// マニフェストが一覧の正。マニフェストに無い画像があると、L2 が画像を取りこぼす。
// 項目に画像が無いのは、承認待ちの候補をまだ作っていないときだけ（approved が false。L2 の最初の実行で作る）。
TEST_CASE("every image in Tests/Images has a manifest entry and every entry has an image or is pending")
{
    const auto directory = std::filesystem::path(SDENGINE_TESTS_DIR) / "Images";
    const auto manifest = SDEngine::Asset::ImageManifest::Load(directory / "manifest.json");
    REQUIRE(manifest.has_value());
    REQUIRE(std::filesystem::exists(directory / "manifest.json"));

    std::vector<std::string> images;
    for (const auto& file : std::filesystem::directory_iterator(directory))
    {
        if (file.path().extension() == ".png")
        {
            images.push_back(file.path().stem().string());
        }
    }
    std::ranges::sort(images);
    // 組み込みのシーンの登録表（"名前"、関数 の並び）。Runtime.Tests は Runtime.exe
    // の登録表をリンクしないので、ソースの文字で引く。
    const std::string built_in_scenes =
        SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Runtime/Runtime/TestScenes.cpp");
    REQUIRE_FALSE(built_in_scenes.empty());
    auto names = manifest->GetNames();
    std::ranges::sort(names);

    for (const auto& image : images)
    {
        INFO("画像: ", image);
        CHECK(std::ranges::binary_search(names, image));
    }

    for (const auto& name : names)
    {
        const auto entry = manifest->Find(name);
        REQUIRE(entry.has_value());
        INFO("項目: ", name);
        CHECK_FALSE(entry->gpu_name.empty());
        CHECK_FALSE(entry->driver_version.empty());
        if (!std::ranges::binary_search(images, name))
        {
            CHECK_FALSE(entry->approved);
        }
        // 描くシーンがある（scene を省略したときは画像の名前）。Tests/Scenes のファイルか、TestScenes.cpp
        // に登録した組み込みのシーンか、リポジトリの直下からの .scene のパス（Assets のデモ。FR-DEMO-02）。
        const std::string scene = entry->scene.empty() ? name : entry->scene;
        INFO("シーン: ", scene);
        const bool is_file =
            std::filesystem::exists(std::filesystem::path(SDENGINE_TESTS_DIR) / "Scenes" / (scene + ".scene"));
        const bool is_builtin = built_in_scenes.find("{\"" + scene + "\"") != std::string::npos;
        const bool is_repository_file =
            scene.ends_with(".scene") && std::filesystem::exists(SDEngine::Tests::FindRepositoryRoot() / scene);
        CHECK((is_file || is_builtin || is_repository_file));
        // 正解画像（kind が reference）は、テストが読む .pfm がある。
        if (entry->kind == "reference")
        {
            CHECK(std::filesystem::exists(directory / "Reference" / (name + ".pfm")));
        }
    }
}

#include <algorithm>
#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageManifest.h"
#include "Common/TestFiles.h"

namespace
{
    // 他社のアップスケーラの画像は、その方式を使える環境でだけ作れる（使えない環境の L2 は SKIP）。
    // 画像が無くてもよい項目は、ここに書いたものだけ。
    constexpr std::array<std::string_view, 3> ENVIRONMENT_DEPENDENT_IMAGES = {
        "test_upscale_dlss",
        "test_upscale_fsr",
        "test_upscale_xess",
    };
} // namespace

// マニフェストが一覧の正。画像と項目は 1 対 1 で、マニフェストに無い画像があると、L2 が画像を取りこぼす。
// 項目に画像が無くてよいのは、環境によって作れない画像だけ。そのときは承認待ち（approved が false）であること。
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
            CHECK(std::ranges::find(ENVIRONMENT_DEPENDENT_IMAGES, name) != ENVIRONMENT_DEPENDENT_IMAGES.end());
            CHECK_FALSE(entry->approved);
        }
        // 描くシーンがある（scene を省略したときは画像の名前）。Runtime の FindTestScene が受け付けるのは、
        // TestScenes.cpp に登録した名前か、リポジトリの直下からの .scene のパスだけ。Tests/Scenes に
        // ファイルがあるだけでは描けないので、登録漏れを見逃さないよう、ファイルの有無では合格にしない。
        const std::string scene = entry->scene.empty() ? name : entry->scene;
        INFO("シーン: ", scene);
        const bool is_builtin = built_in_scenes.find("{\"" + scene + "\"") != std::string::npos;
        const bool is_repository_file =
            scene.ends_with(".scene") && std::filesystem::exists(SDEngine::Tests::FindRepositoryRoot() / scene);
        CHECK((is_builtin || is_repository_file));
        // 正解画像（kind が reference）は、テストが読む .pfm がある。
        if (entry->kind == "reference")
        {
            CHECK(std::filesystem::exists(directory / "Reference" / (name + ".pfm")));
        }
    }
}

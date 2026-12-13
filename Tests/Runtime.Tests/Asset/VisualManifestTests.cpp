#include <filesystem>
#include <set>
#include <string>

#include <doctest/doctest.h>

#include "Asset/ImageManifest.h"
#include "Common/TestFiles.h"

namespace
{
    namespace fs = std::filesystem;

    // 2 段のフォルダ <機能>/<項目> の名前を、"<機能>/<項目>" の形で集める。
    // 項目の定義は <項目>.json で、同じフォルダの <項目>.regions.json は判定の領域なので項目に数えない。
    std::set<std::string> CollectSceneItems(const fs::path& root)
    {
        std::set<std::string> items;
        for (const auto& feature : fs::directory_iterator(root))
        {
            if (!feature.is_directory())
            {
                continue;
            }
            for (const auto& file : fs::directory_iterator(feature.path()))
            {
                const auto name = file.path().filename().string();
                if (!file.is_regular_file() || file.path().extension() != ".json" || name.ends_with(".regions.json"))
                {
                    continue;
                }
                items.insert(feature.path().filename().string() + "/" + file.path().stem().string());
            }
        }
        return items;
    }

    std::set<std::string> CollectImageItems(const fs::path& root)
    {
        std::set<std::string> items;
        for (const auto& feature : fs::directory_iterator(root))
        {
            if (!feature.is_directory())
            {
                continue;
            }
            for (const auto& item : fs::directory_iterator(feature.path()))
            {
                if (item.is_directory())
                {
                    items.insert(feature.path().filename().string() + "/" + item.path().filename().string());
                }
            }
        }
        return items;
    }
}

// 項目の定義、画像の組、manifest のどれかだけを足したり消したりすると、ビジュアルテストが撮らない項目や
// 承認の状態が分からない組が黙って残るので、3 つが同じ名前の集合であることを確かめる。
TEST_CASE("visual manifest, scene items and image folders list the same items")
{
    const auto root = SDEngine::Tests::FindRepositoryRoot();
    const auto scenes = CollectSceneItems(root / "Tests" / "Scenes" / "visual");
    const auto images = CollectImageItems(root / "Tests" / "Images" / "Visual");
    const auto manifest = SDEngine::Asset::ImageManifest::Load(root / "Tests" / "Images" / "Visual" / "manifest.json");
    REQUIRE(manifest.has_value());
    const auto names = manifest->GetNames();
    const std::set<std::string> entries(names.begin(), names.end());

    CHECK_FALSE(scenes.empty());
    CHECK(scenes == images);
    CHECK(scenes == entries);
    // 集合が違うときに、どの名前がずれたかをログに出す。
    for (const auto& name : scenes)
    {
        INFO(name);
        CHECK(images.contains(name));
        CHECK(entries.contains(name));
    }
    for (const auto& name : entries)
    {
        INFO(name);
        CHECK(scenes.contains(name));
    }
}

// 候補（approved が false）と golden（true）の区別は組ごとの approved で付けるので、どの組も、
// 撮った環境（GPU とドライバ）を持っていること。環境が無いと STALE の判定ができない。
TEST_CASE("every visual manifest entry records the GPU and driver it was captured on")
{
    const auto root = SDEngine::Tests::FindRepositoryRoot();
    const auto manifest = SDEngine::Asset::ImageManifest::Load(root / "Tests" / "Images" / "Visual" / "manifest.json");
    REQUIRE(manifest.has_value());
    for (const auto& name : manifest->GetNames())
    {
        INFO(name);
        const auto entry = manifest->Find(name);
        REQUIRE(entry.has_value());
        CHECK_FALSE(entry->gpu_name.empty());
        CHECK_FALSE(entry->driver_version.empty());
    }
}

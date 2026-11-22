#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageManifest.h"

// マニフェストが一覧の正（FR-TST-04）。画像と項目が 1 対 1 でなければ、L2 が画像を取りこぼす。
TEST_CASE("every image in Tests/Images has a manifest entry and every entry has an image")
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
    auto names = manifest->GetNames();
    std::ranges::sort(names);
    CHECK(images == names);

    for (const auto& name : names)
    {
        const auto entry = manifest->Find(name);
        REQUIRE(entry.has_value());
        INFO("項目: ", name);
        CHECK_FALSE(entry->gpu_name.empty());
        CHECK_FALSE(entry->driver_version.empty());
    }
}

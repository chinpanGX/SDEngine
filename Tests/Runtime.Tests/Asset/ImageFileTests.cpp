#include <cstdint>
#include <filesystem>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageFile.h"
#include "Asset/ImageManifest.h"
#include "Common/TestFiles.h"

// 一時フォルダは、プロセスの番号付きの共通の関数で作る。決まった名前だと、並列の doctest や
// ほかの worktree のテストと同じフォルダを消し合う。
using SDEngine::Tests::MakeTemporaryDirectory;

TEST_CASE("a PNG written and read back has the same pixels")
{
    constexpr uint32_t WIDTH = 7;
    constexpr uint32_t HEIGHT = 5;
    std::vector<uint8_t> pixels(WIDTH * HEIGHT * 4);
    for (uint32_t index = 0; index < pixels.size(); ++index)
    {
        // 透明度も含めて、チャンネルごとに違う値にする（RGBA と BGRA の取り違えが分かるように）。
        pixels[index] = static_cast<uint8_t>((index * 37 + 11) % 256);
    }
    const auto path = MakeTemporaryDirectory() / "pattern.png";
    REQUIRE(SDEngine::Asset::SaveImagePng(path, pixels, WIDTH, HEIGHT).has_value());

    const auto loaded = SDEngine::Asset::LoadImagePng(path);
    REQUIRE(loaded.has_value());
    CHECK(loaded->width == WIDTH);
    CHECK(loaded->height == HEIGHT);
    CHECK(loaded->pixels == pixels);
}

TEST_CASE("loading a PNG that does not exist fails")
{
    const auto loaded = SDEngine::Asset::LoadImagePng(MakeTemporaryDirectory() / "missing.png");
    CHECK_FALSE(loaded.has_value());
}

TEST_CASE("the manifest keeps approved, GPU name and driver version for each image")
{
    const auto path = MakeTemporaryDirectory() / "manifest.json";
    SDEngine::Asset::ImageManifest manifest;
    manifest.Set("test_scene", {.approved = true, .gpu_name = "GPU の名前", .driver_version = "1.2.3.4"});
    REQUIRE(manifest.Save(path).has_value());

    const auto loaded = SDEngine::Asset::ImageManifest::Load(path);
    REQUIRE(loaded.has_value());
    const auto entry = loaded->Find("test_scene");
    REQUIRE(entry.has_value());
    CHECK(entry->approved);
    CHECK(entry->gpu_name == "GPU の名前");
    CHECK(entry->driver_version == "1.2.3.4");
    CHECK_FALSE(loaded->Find("other_scene").has_value());
}

TEST_CASE("the manifest keeps the optional args and scene, and they stay empty when omitted")
{
    const auto path = MakeTemporaryDirectory() / "manifest.json";
    SDEngine::Asset::ImageManifest manifest;
    manifest.Set("with_args",
                 {.gpu_name = "g", .driver_version = "1", .args = {"--animation-time", "0.5"}, .scene = "other"});
    manifest.Set("plain", {.gpu_name = "g", .driver_version = "1"});
    REQUIRE(manifest.Save(path).has_value());

    const auto loaded = SDEngine::Asset::ImageManifest::Load(path);
    REQUIRE(loaded.has_value());
    const auto with_args = loaded->Find("with_args");
    REQUIRE(with_args.has_value());
    CHECK(with_args->args == std::vector<std::string>{"--animation-time", "0.5"});
    CHECK(with_args->scene == "other");
    const auto plain = loaded->Find("plain");
    REQUIRE(plain.has_value());
    CHECK(plain->args.empty());
    CHECK(plain->scene.empty());
}

// RT を使う印は、保存して読み直しても残る（承認で書き直したときに消えると、RT の無い PC で SKIP にならない）。
TEST_CASE("the manifest keeps the raytracing mark, and it stays false when omitted")
{
    const auto path = MakeTemporaryDirectory() / "manifest.json";
    SDEngine::Asset::ImageManifest manifest;
    manifest.Set("with_rays", {.gpu_name = "g", .driver_version = "1", .requires_raytracing = true});
    manifest.Set("plain", {.gpu_name = "g", .driver_version = "1"});
    REQUIRE(manifest.Save(path).has_value());

    const auto loaded = SDEngine::Asset::ImageManifest::Load(path);
    REQUIRE(loaded.has_value());
    const auto with_rays = loaded->Find("with_rays");
    REQUIRE(with_rays.has_value());
    CHECK(with_rays->requires_raytracing);
    const auto plain = loaded->Find("plain");
    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->requires_raytracing);
}

TEST_CASE("a manifest that does not exist loads as empty")
{
    const auto loaded = SDEngine::Asset::ImageManifest::Load(MakeTemporaryDirectory() / "manifest.json");
    REQUIRE(loaded.has_value());
    CHECK(loaded->GetNames().empty());
}

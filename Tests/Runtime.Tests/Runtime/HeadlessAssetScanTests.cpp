#include <filesystem>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Runtime/HeadlessAssetScan.h"

TEST_CASE("ヘッドレスの撮影は --project-dir を根にしてアセットを読む")
{
    const std::filesystem::path project = "C:/Projects/Game";
    const std::vector<std::filesystem::path> asset_roots = {
        project / "Packages" / "Extra", // 根の中（絶対）
        "Shared/Models",                // 根の中（相対は根から）
        "C:/Elsewhere/Assets",          // 根の外
        "../Outside",                   // 根の外（相対）
    };
    // シーンごとの既定（リポジトリやテストデータの走査先）は、--project-dir があれば使わない。
    const SDEngine::HeadlessAssetScan scan =
        SDEngine::ResolveHeadlessAssetScan({.project_dir = project,
                                            .data_directory = "C:/Repo/Tests/Data",
                                            .repo_asset_folder = "Assets",
                                            .extra_repo_asset_folder = "Assets/Motions",
                                            .asset_folder = "Sponza",
                                            .asset_roots = asset_roots});
    CHECK(scan.root == project);
    CHECK(scan.folders == std::vector<std::string>{"Assets", "Packages/Extra", "Shared/Models"});
    CHECK(scan.ignored_roots == std::vector<std::filesystem::path>{"C:/Elsewhere/Assets", "../Outside"});
}

TEST_CASE("ヘッドレスの撮影は --project-dir が無ければ Tests/Data の道のまま")
{
    const std::filesystem::path data = "C:/Repo/Tests/Data";
    const std::vector<std::filesystem::path> asset_roots = {data / "Extra", "C:/Repo/Other"};

    SUBCASE("リポジトリの走査先があれば、根はリポジトリ直下")
    {
        const SDEngine::HeadlessAssetScan scan =
            SDEngine::ResolveHeadlessAssetScan({.data_directory = data,
                                                .repo_asset_folder = "Assets",
                                                .extra_repo_asset_folder = "Assets/Motions",
                                                .asset_folder = "Sponza",
                                                .asset_roots = asset_roots});
        CHECK(scan.root == std::filesystem::path("C:/Repo"));
        CHECK(scan.folders ==
              std::vector<std::string>{"Assets", "Assets/Motions", "Tests/Data/Sponza", "Tests/Data/Extra"});
        CHECK(scan.ignored_roots == std::vector<std::filesystem::path>{"C:/Repo/Other"});
    }
    SUBCASE("無ければ、根は Tests/Data")
    {
        const SDEngine::HeadlessAssetScan scan = SDEngine::ResolveHeadlessAssetScan(
            {.data_directory = data, .asset_folder = "Sponza", .asset_roots = asset_roots});
        CHECK(scan.root == data);
        CHECK(scan.folders == std::vector<std::string>{"Sponza", "Extra"});
        CHECK(scan.ignored_roots == std::vector<std::filesystem::path>{"C:/Repo/Other"});
    }
    SUBCASE("走査先が無ければ、フォルダは空")
    {
        const SDEngine::HeadlessAssetScan scan = SDEngine::ResolveHeadlessAssetScan({.data_directory = data});
        CHECK(scan.root == data);
        CHECK(scan.folders.empty());
    }
}

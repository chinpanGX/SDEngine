#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "Scene/ProjectSettings.h"

namespace
{
    using SDEngine::Asset::ProjectSettings;
    using SDEngine::Tests::TemporaryDirectory;

    std::filesystem::path MakeProject(const TemporaryDirectory& directory)
    {
        const std::filesystem::path project = directory.GetPath() / "MyGame";
        std::filesystem::create_directories(project / "Assets");
        return project;
    }

    void WriteFile(const std::filesystem::path& file, std::string_view text)
    {
        std::filesystem::create_directories(file.parent_path());
        SDEngine::Tests::WriteTextFile(file, text);
    }

    // 2 秒まで update を繰り返し、真を返したら真。
    bool WaitUntil(const std::function<bool()>& update)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (update())
            {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }

    const ProjectSettings DEFAULTS{.product_name = "MyGame"};
}

TEST_CASE("ProjectSettings: a missing asset uses the folder name")
{
    const TemporaryDirectory directory;
    const std::filesystem::path project = MakeProject(directory);
    CHECK(SDEngine::Scene::LoadProjectSettings(project) == DEFAULTS);
    // 終わりに区切りがあっても、名前は空にならない。
    CHECK(SDEngine::Scene::LoadProjectSettings(project / "") == DEFAULTS);
}

TEST_CASE("ProjectSettings: a broken asset warns and uses the defaults")
{
    const TemporaryDirectory directory;
    const std::filesystem::path project = MakeProject(directory);
    WriteFile(SDEngine::Scene::GetProjectSettingsAssetPath(project), "[broken");
    std::vector<std::string> warnings;
    const SDEngine::LogSinkHandle sink = SDEngine::AddLogSink([&warnings](const SDEngine::LogEntry& entry) {
        if (entry.level == SDEngine::LogLevel::Warning)
        {
            warnings.push_back(entry.message);
        }
    });
    const ProjectSettings broken = SDEngine::Scene::LoadProjectSettings(project);
    SDEngine::RemoveLogSink(sink);

    CHECK(broken == DEFAULTS);
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].contains("Assets/Settings/ProjectSettings.asset"));
}

TEST_CASE("ProjectSettings: a changed file is read again")
{
    const TemporaryDirectory directory;
    const std::filesystem::path project = MakeProject(directory);
    auto reloader = SDEngine::Scene::ProjectSettingsReloader::Create(project);
    REQUIRE(reloader.has_value());
    CHECK_FALSE((*reloader)->Update().has_value());

    // 書き終える前の知らせで読むと、途中の値になる。期待する値になるまで待つ。
    const std::filesystem::path path = SDEngine::Scene::GetProjectSettingsAssetPath(project);
    WriteFile(path, SDEngine::Tests::ReadAllBytes(SDEngine::Tests::TestDataPath("ProjectSettings/known.asset")));
    const ProjectSettings known{
        .company_name = " 確認: 会社 #1 ", .product_name = "プレイヤー確認", .version = "1.2.3"};
    CHECK(WaitUntil([&]() { return (*reloader)->Update() == known; }));

    WriteFile(path,
              "--- !u!129 &1\nPlayerSettings:\n  companyName: 会社\n  productName: ゲーム\n  bundleVersion: 2.0.0\n");
    const ProjectSettings changed{.company_name = "会社", .product_name = "ゲーム", .version = "2.0.0"};
    CHECK(WaitUntil([&]() { return (*reloader)->Update() == changed; }));

    std::filesystem::remove(path);
    CHECK(WaitUntil([&]() { return (*reloader)->Update() == DEFAULTS; }));
    // OS は、書いた知らせを消したあとに届けることがあり、消した知らせがもう 1 回の変更になる。知らせが尽きるまで待つ。
    CHECK(WaitUntil([&]() { return !(*reloader)->Update().has_value(); }));
}

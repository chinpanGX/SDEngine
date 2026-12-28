#include <chrono>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include <doctest/doctest.h>

#include <windows.h>

#include "Common/TemporaryDirectory.h"
#include "Core/Log.h"
#include "Runtime/App/PersistentData.h"
#include "Runtime/App/PlayerConfig.h"
#include "Runtime/CommandLine.h"
#include "Scene/Application.h"
#include "Scene/ProjectSettings.h"

namespace
{
    using SDEngine::CommandLineOptions;
    using SDEngine::ShouldUsePersistentData;
    using SDEngine::App::ApplyPersistentDataPath;
    using SDEngine::App::CreatePersistentDataReloader;
    using SDEngine::App::PersistentDataScope;
    using SDEngine::Scene::Application;
    using SDEngine::Tests::TemporaryDirectory;

    // 終わりに必ず既定に戻し、ほかのテストが消えたフォルダを使わないようにする。
    struct DefaultPathReset
    {
        ~DefaultPathReset()
        {
            SDEngine::Scene::SetPersistentDataPath({});
        }
    };

    CommandLineOptions MakeSceneOptions()
    {
        CommandLineOptions options;
        options.scene = "Assets/Scenes/a.scene";
        return options;
    }

    void WriteSettings(const std::filesystem::path& project, std::string_view product_name)
    {
        const std::filesystem::path file = SDEngine::Scene::GetProjectSettingsAssetPath(project);
        std::filesystem::create_directories(file.parent_path());
        SDEngine::Tests::WriteTextFile(
            file, std::format("--- !u!129 &1\nPlayerSettings:\n  companyName: 会社\n  productName: {}\n"
                              "  bundleVersion: 1.2.3\n",
                              product_name));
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
}

// --null-render は --editor が無いと解析でエラーになるので、解析を通さずに値を作る。
TEST_CASE("persistent data option: automated runs use a temporary folder")
{
    CHECK(ShouldUsePersistentData(CommandLineOptions{}));

    CommandLineOptions editor;
    editor.editor_endpoint.emplace();
    CHECK(ShouldUsePersistentData(editor));

    CommandLineOptions null_render;
    null_render.null_render = true;
    CHECK_FALSE(ShouldUsePersistentData(null_render));

    CommandLineOptions capture_lockstep;
    capture_lockstep.capture_lockstep = true;
    CHECK_FALSE(ShouldUsePersistentData(capture_lockstep));

    CommandLineOptions test_mode;
    test_mode.test_mode = true;
    CHECK_FALSE(ShouldUsePersistentData(test_mode));

    CHECK_FALSE(ShouldUsePersistentData(MakeSceneOptions()));

    CommandLineOptions run_tests;
    run_tests.run_tests = SDEngine::ScriptTestMode::Play;
    CHECK_FALSE(ShouldUsePersistentData(run_tests));

    CommandLineOptions visual_item;
    visual_item.visual_item.emplace();
    CHECK_FALSE(ShouldUsePersistentData(visual_item));
}

TEST_CASE("PersistentData: the scope removes the temporary folder")
{
    SDEngine::Scene::SetPersistentDataPath({});
    std::filesystem::path path;
    {
        const PersistentDataScope scope{CommandLineOptions{}};
        path = Application::GetPersistentDataPath();
        CHECK(std::filesystem::is_directory(path));
    }
    CHECK_FALSE(std::filesystem::exists(path));
}

TEST_CASE("PersistentData: automated runs ignore the settings")
{
    const TemporaryDirectory root;
    const DefaultPathReset reset;
    SDEngine::Scene::SetPersistentDataPath({});
    ApplyPersistentDataPath(MakeSceneOptions(), {.company_name = "会社", .product_name = "ゲーム"}, root.GetPath());

    const std::filesystem::path path = Application::GetPersistentDataPath();
    CHECK(path == std::filesystem::temp_directory_path() / "SDEngine" / "PersistentData" /
                      std::to_string(GetCurrentProcessId()));
    CHECK(std::filesystem::is_directory(path));
    CHECK(std::filesystem::is_empty(root.GetPath()));
}

TEST_CASE("PersistentData: the editor and the player use the same path")
{
    const TemporaryDirectory project;
    const TemporaryDirectory root;
    const DefaultPathReset reset;
    const std::filesystem::path expected = root.GetPath() / "会社" / "ゲーム";
    WriteSettings(project.GetPath(), "ゲーム");
    const std::filesystem::path player_json = project.GetPath() / "player.json";
    SDEngine::Tests::WriteTextFile(
        player_json,
        R"({"startScene": "a.scene", "companyName": "会社", "productName": "ゲーム", "version": "1.2.3"})");

    ApplyPersistentDataPath({}, SDEngine::Scene::LoadProjectSettings(project.GetPath()), root.GetPath());
    CHECK(Application::GetPersistentDataPath() == expected);

    SDEngine::Scene::SetPersistentDataPath({});
    const auto config = SDEngine::App::LoadPlayerConfig(player_json);
    REQUIRE(config.has_value());
    ApplyPersistentDataPath({}, config->settings, root.GetPath());
    CHECK(Application::GetPersistentDataPath() == expected);
}

TEST_CASE("PersistentData: the root is LocalLow")
{
    const auto root = SDEngine::App::FindPersistentDataRoot();
    REQUIRE(root.has_value());
    CHECK(root->generic_string().ends_with("AppData/LocalLow"));
    CHECK(std::filesystem::is_directory(*root));
}

TEST_CASE("PersistentData: the argument wins over the settings")
{
    const TemporaryDirectory directory;
    const TemporaryDirectory root;
    const DefaultPathReset reset;
    CommandLineOptions options;
    options.persistent_data_dir = directory.GetPath() / "chosen";
    {
        const PersistentDataScope scope(options);
        ApplyPersistentDataPath(options, {.company_name = "会社", .product_name = "ゲーム"}, root.GetPath());
        CHECK(Application::GetPersistentDataPath() == *options.persistent_data_dir);
    }
    CHECK(std::filesystem::is_directory(*options.persistent_data_dir));
}

TEST_CASE("PersistentData: a changed name changes the path")
{
    const TemporaryDirectory project;
    const TemporaryDirectory root;
    const DefaultPathReset reset;
    WriteSettings(project.GetPath(), "ゲーム");
    ApplyPersistentDataPath({}, SDEngine::Scene::LoadProjectSettings(project.GetPath()), root.GetPath());
    auto reloader = CreatePersistentDataReloader({}, project.GetPath(), root.GetPath());
    REQUIRE(reloader.has_value());
    CHECK(Application::GetPersistentDataPath() == root.GetPath() / "会社" / "ゲーム");

    const std::filesystem::path changed = root.GetPath() / "会社" / "変更後";
    WriteSettings(project.GetPath(), "変更後");
    CHECK(WaitUntil([&]() {
        reloader->Update();
        return Application::GetPersistentDataPath() == changed;
    }));
    CHECK(std::filesystem::is_directory(changed));

    bool has_error = false;
    const SDEngine::LogSinkHandle sink = SDEngine::AddLogSink([&has_error](const SDEngine::LogEntry& entry) {
        has_error = has_error || entry.level == SDEngine::LogLevel::Error;
    });
    WriteSettings(project.GetPath(), "CON");
    CHECK(WaitUntil([&]() {
        reloader->Update();
        return Application::GetPersistentDataPath().empty();
    }));
    SDEngine::RemoveLogSink(sink);
    CHECK(has_error);
}

TEST_CASE("PersistentData: no reloader when the path is fixed")
{
    const TemporaryDirectory project;
    const TemporaryDirectory root;
    CommandLineOptions chosen;
    chosen.persistent_data_dir = root.GetPath() / "chosen";
    CommandLineOptions null_render;
    null_render.null_render = true;
    CHECK_FALSE(CreatePersistentDataReloader(chosen, project.GetPath(), root.GetPath()).has_value());
    CHECK_FALSE(CreatePersistentDataReloader(null_render, project.GetPath(), root.GetPath()).has_value());
    CHECK_FALSE(CreatePersistentDataReloader({}, project.GetPath(), std::nullopt).has_value());
}

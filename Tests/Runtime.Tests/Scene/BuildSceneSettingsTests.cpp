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
#include "Scene/BuildSceneSettings.h"

namespace
{
    using SDEngine::LogLevel;
    using SDEngine::Asset::BuildSceneList;
    using SDEngine::Scene::BuildSceneListReloader;
    using SDEngine::Tests::TemporaryDirectory;

    constexpr std::string_view ONE_ROW =
        "%YAML 1.1\n--- !u!1045 &1\nEditorBuildSettings:\n  m_Scenes:\n"
        "  - enabled: 1\n    path: Assets/A.scene\n    guid: a1000000000000000000000000000001\n";

    // 一時のプロジェクトと、その間に出たログ。
    struct Fixture
    {
        Fixture()
        {
            std::filesystem::create_directories(this->path.parent_path());
        }

        ~Fixture()
        {
            SDEngine::RemoveLogSink(this->sink);
        }

        Fixture(const Fixture&) = delete;
        Fixture& operator=(const Fixture&) = delete;

        void Write(std::string_view text) const
        {
            SDEngine::Tests::WriteTextFile(this->path, text);
        }

        [[nodiscard]] std::vector<std::string> Messages(LogLevel level) const
        {
            std::vector<std::string> messages;
            for (const SDEngine::LogEntry& entry : this->entries)
            {
                if (entry.level == level)
                {
                    messages.push_back(entry.message);
                }
            }
            return messages;
        }

        TemporaryDirectory project;
        std::filesystem::path path = SDEngine::Scene::GetBuildSceneListAssetPath(project.GetPath());
        std::vector<SDEngine::LogEntry> entries;
        SDEngine::LogSinkHandle sink = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
            if (entry.category == "Scene")
            {
                this->entries.push_back(entry);
            }
        });
    };

    std::string KnownText()
    {
        return SDEngine::Tests::ReadAllBytes(SDEngine::Tests::TestDataPath("EditorBuildSettings/known.asset"));
    }

    // 上限の時間まで update を繰り返し、真を返したら真。
    bool WaitUntil(const std::function<bool()>& update, std::chrono::milliseconds limit = std::chrono::seconds(2))
    {
        const auto deadline = std::chrono::steady_clock::now() + limit;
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

    // 変更の知らせが続けて来る間、読み直しを続ける。
    void KeepUpdating(BuildSceneListReloader& reloader, BuildSceneList& list)
    {
        WaitUntil(
            [&]() {
                static_cast<void>(reloader.Update(list));
                return false;
            },
            std::chrono::milliseconds(500));
    }
}

TEST_CASE("build scene settings: a changed file is read again")
{
    const Fixture fixture;
    BuildSceneList list;
    auto reloader = BuildSceneListReloader::Create(fixture.project.GetPath());
    REQUIRE(reloader.has_value());
    CHECK_FALSE((*reloader)->Update(list));

    fixture.Write(KnownText());
    // 書き終える前の知らせで読むと、途中の値になる。見本の行数になるまで待つ。
    CHECK(WaitUntil([&]() { return (*reloader)->Update(list) && list.scenes.size() == 5; }));

    std::filesystem::remove(fixture.path);
    CHECK(WaitUntil([&]() { return (*reloader)->Update(list) && list.scenes.empty(); }));
    CHECK_FALSE((*reloader)->Update(list));
}

TEST_CASE("build scene settings: broken file keeps the previous list")
{
    const Fixture fixture;
    fixture.Write(KnownText());
    BuildSceneList list;
    std::string error = BuildSceneListReloader::Load(fixture.project.GetPath(), list);
    CHECK(error.empty());
    REQUIRE(list.scenes.size() == 5);
    const BuildSceneList known = list;
    auto reloader = BuildSceneListReloader::Create(fixture.project.GetPath(), error);
    REQUIRE(reloader.has_value());

    fixture.Write("[broken");
    CHECK(WaitUntil([&]() {
        static_cast<void>((*reloader)->Update(list));
        return !fixture.Messages(LogLevel::Error).empty();
    }));
    fixture.Write("[broken");
    KeepUpdating(**reloader, list);

    const std::vector<std::string> errors = fixture.Messages(LogLevel::Error);
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].contains("Assets/Settings/EditorBuildSettings.asset"));
    CHECK(list == known);

    fixture.Write(ONE_ROW);
    CHECK(WaitUntil([&]() { return (*reloader)->Update(list) && list.scenes.size() == 1; }));
}

TEST_CASE("build scene settings: broken file at startup")
{
    const Fixture fixture;
    fixture.Write("[broken");
    BuildSceneList list;
    std::string error = BuildSceneListReloader::Load(fixture.project.GetPath(), list);
    CHECK_FALSE(error.empty());
    auto reloader = BuildSceneListReloader::Create(fixture.project.GetPath(), error);
    REQUIRE(reloader.has_value());

    fixture.Write("[broken");
    KeepUpdating(**reloader, list);
    CHECK(fixture.Messages(LogLevel::Error).size() == 1);
    CHECK(list.scenes.empty());

    fixture.Write(KnownText());
    CHECK(WaitUntil([&]() { return (*reloader)->Update(list) && list.scenes.size() == 5; }));

    fixture.Write("[broken");
    CHECK(WaitUntil([&]() {
        static_cast<void>((*reloader)->Update(list));
        return fixture.Messages(LogLevel::Error).size() == 2;
    }));
    CHECK(list.scenes.size() == 5);
}

TEST_CASE("build scene settings: a loaded list is logged")
{
    const Fixture fixture;
    fixture.Write(KnownText());
    BuildSceneList list;

    CHECK(BuildSceneListReloader::Load(fixture.project.GetPath(), list).empty());

    const std::vector<std::string> messages = fixture.Messages(LogLevel::Info);
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].starts_with("書き出すシーンの一覧: "));
    CHECK(messages[0].ends_with("（全 5 行、オン 4 行）"));
}

TEST_CASE("build scene settings: a missing file gives an empty list")
{
    const Fixture fixture;
    BuildSceneList list{.scenes = {{.path = "Assets/A.scene"}}};

    CHECK(BuildSceneListReloader::Load(fixture.project.GetPath(), list).empty());

    CHECK(list.scenes.empty());
    CHECK(fixture.Messages(LogLevel::Error).empty());
    CHECK(fixture.Messages(LogLevel::Info).size() == 1);
}

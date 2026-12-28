#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include <windows.h>

#include "Common/HeldFile.h"
#include "Common/PlayerPrefsGuard.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "EditorLink/PlayerPrefsCommands.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/Application.h"
#include "Scene/PlayerPrefs.h"

namespace
{
    using SDEngine::LogLevel;
    using SDEngine::EditorLink::ClearPlayerPrefs;
    using SDEngine::EditorLink::HandlePlayerPrefsMessage;
    using SDEngine::EditorLink::MakeEnvelope;
    using SDEngine::Scene::PlayerPrefs;
    using SDEngine::Tests::HeldFile;
    using SDEngine::Tests::PlayerPrefsGuard;
    using SDEngine::Tests::TemporaryDirectory;

    constexpr std::string_view FILE_NAME = "PlayerPrefs.json";

    std::filesystem::path PlaceFile(const std::filesystem::path& folder, std::string_view text)
    {
        std::filesystem::create_directories(folder);
        SDEngine::Tests::WriteTextFile(folder / FILE_NAME, text);
        return folder / FILE_NAME;
    }

    void Clear()
    {
        HandlePlayerPrefsMessage(MakeEnvelope(ClearPlayerPrefs{}));
    }

    class LogCounter
    {
      public:
        explicit LogCounter(LogLevel level)
            : sink(SDEngine::AddLogSink(
                  [this, level](const SDEngine::LogEntry& entry) { this->count += entry.level == level ? 1u : 0u; }))
        {
        }

        ~LogCounter()
        {
            SDEngine::RemoveLogSink(this->sink);
        }

        LogCounter(const LogCounter&) = delete;
        LogCounter& operator=(const LogCounter&) = delete;

        uint32_t count = 0;

      private:
        SDEngine::LogSinkHandle sink;
    };
}

TEST_CASE("PlayerPrefsCommands: clears memory and the file")
{
    const PlayerPrefsGuard guard;
    const std::filesystem::path path = guard.GetPath() / FILE_NAME;
    PlayerPrefs::SetInt("saved", 1);
    REQUIRE(PlayerPrefs::Save().has_value());
    REQUIRE(std::filesystem::exists(path));
    PlayerPrefs::SetInt("unsaved", 2);

    Clear();

    CHECK_FALSE(PlayerPrefs::HasKey("saved"));
    CHECK_FALSE(PlayerPrefs::HasKey("unsaved"));
    CHECK_FALSE(std::filesystem::exists(path));
    CHECK(PlayerPrefs::Save().has_value());
    CHECK_FALSE(std::filesystem::exists(path));
}

TEST_CASE("PlayerPrefsCommands: clears a file that was not read")
{
    const PlayerPrefsGuard guard;
    const auto path = PlaceFile(guard.GetPath(), R"({"a":{"int":1}})");

    Clear();

    CHECK_FALSE(std::filesystem::exists(path));
    CHECK_FALSE(PlayerPrefs::HasKey("a"));
}

TEST_CASE("PlayerPrefsCommands: other files and messages are untouched")
{
    const PlayerPrefsGuard guard;
    const auto path = PlaceFile(guard.GetPath(), R"({"a":{"int":1}})");
    const std::filesystem::path save = guard.GetPath() / "Saves" / "a.json";
    std::filesystem::create_directories(save.parent_path());
    SDEngine::Tests::WriteTextFile(save, "{}");

    HandlePlayerPrefsMessage(MakeEnvelope(SDEngine::EditorLink::StopAudioPreview{}));
    CHECK(PlayerPrefs::GetInt("a") == 1);
    CHECK(std::filesystem::exists(path));

    Clear();
    CHECK_FALSE(std::filesystem::exists(path));
    CHECK(SDEngine::Tests::ReadAllBytes(save) == "{}");
}

TEST_CASE("PlayerPrefsCommands: a broken file is removed")
{
    const PlayerPrefsGuard guard;
    const auto path = PlaceFile(guard.GetPath(), R"({"a":{"int":)");

    SUBCASE("読む前")
    {
    }
    SUBCASE("読んだあと")
    {
        CHECK_FALSE(PlayerPrefs::HasKey("a"));
    }
    Clear();

    CHECK_FALSE(std::filesystem::exists(path));
    const LogCounter warnings(LogLevel::Warning);
    const LogCounter errors(LogLevel::Error);
    CHECK_FALSE(PlayerPrefs::HasKey("a"));
    CHECK(warnings.count == 0);
    CHECK(errors.count == 0);
}

TEST_CASE("PlayerPrefsCommands: a renamed project clears both folders")
{
    const PlayerPrefsGuard guard;
    const TemporaryDirectory other;
    const std::filesystem::path path_a = guard.GetPath() / FILE_NAME;
    PlayerPrefs::SetInt("a", 1);
    REQUIRE(PlayerPrefs::Save().has_value());
    REQUIRE(std::filesystem::exists(path_a));
    const auto path_b = PlaceFile(other.GetPath(), R"({"b":{"int":2}})");
    SDEngine::Scene::SetPersistentDataPath(other.GetPath());

    Clear();

    CHECK_FALSE(std::filesystem::exists(path_a));
    CHECK_FALSE(std::filesystem::exists(path_b));
    CHECK_FALSE(PlayerPrefs::HasKey("a"));
    CHECK_FALSE(PlayerPrefs::HasKey("b"));
}

TEST_CASE("PlayerPrefsCommands: a file that cannot be opened")
{
    const PlayerPrefsGuard guard;
    const std::string text = R"({"a":{"int":1}})";
    const auto path = PlaceFile(guard.GetPath(), text);
    {
        const HeldFile held(path, 0);
        REQUIRE(held.IsOpen());
        CHECK_FALSE(PlayerPrefs::HasKey("a"));
        const LogCounter errors(LogLevel::Error);
        Clear();
        CHECK(errors.count == 1);
    }
    CHECK(SDEngine::Tests::ReadAllBytes(path) == text);

    Clear();
    CHECK_FALSE(std::filesystem::exists(path));
    PlayerPrefs::SetInt("b", 2);
    CHECK(PlayerPrefs::Save().has_value());
    CHECK(std::filesystem::exists(path));
}

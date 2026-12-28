#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/AllocationCounter.h"
#include "Common/HeldFile.h"
#include "Common/PlayerPrefsGuard.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Scene/Application.h"
#include "Scene/PlayController.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/Scene.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"

using SDEngine::Scene::PlayerPrefs;
using SDEngine::Scene::ReleasePlayerPrefs;
using SDEngine::Tests::HeldFile;
using SDEngine::Tests::PlayerPrefsGuard;

namespace
{
    constexpr std::string_view FILE_NAME = "PlayerPrefs.json";
    constexpr std::string_view NULL_INSIDE("ab\0cd", 5);

    struct LogCapture
    {
        std::vector<std::string> warnings;
        std::vector<std::string> errors;
        SDEngine::LogSinkHandle handle;

        LogCapture()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  if (entry.level == SDEngine::LogLevel::Warning)
                  {
                      this->warnings.push_back(entry.message);
                  }
                  if (entry.level == SDEngine::LogLevel::Error)
                  {
                      this->errors.push_back(entry.message);
                  }
              }))
        {
        }

        ~LogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        LogCapture(const LogCapture&) = delete;
        LogCapture& operator=(const LogCapture&) = delete;
    };

    std::filesystem::path PlaceFile(const std::filesystem::path& folder, std::string_view text)
    {
        std::filesystem::create_directories(folder);
        SDEngine::Tests::WriteTextFile(folder / FILE_NAME, text);
        return folder / FILE_NAME;
    }

    nlohmann::json ReadJson(const std::filesystem::path& path)
    {
        return nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(path), nullptr, false);
    }

    nlohmann::json Int(int32_t value)
    {
        return {{"int", value}};
    }

    void SaveAndReload()
    {
        REQUIRE(PlayerPrefs::Save().has_value());
        ReleasePlayerPrefs();
    }

    class CurrentPathGuard
    {
      public:
        explicit CurrentPathGuard(const std::filesystem::path& path) : previous(std::filesystem::current_path())
        {
            std::filesystem::current_path(path);
        }

        ~CurrentPathGuard()
        {
            std::error_code error;
            std::filesystem::current_path(this->previous, error);
        }

        CurrentPathGuard(const CurrentPathGuard&) = delete;
        CurrentPathGuard& operator=(const CurrentPathGuard&) = delete;

      private:
        std::filesystem::path previous;
    };
}

TEST_CASE("PlayerPrefs: a missing name gives the default")
{
    const PlayerPrefsGuard guard;
    CHECK(PlayerPrefs::GetInt("a") == 0);
    CHECK(PlayerPrefs::GetFloat("a") == 0.0f);
    CHECK(PlayerPrefs::GetString("a").empty());
    CHECK(PlayerPrefs::GetInt("a", 3) == 3);
    CHECK(PlayerPrefs::GetFloat("a", 1.5f) == 1.5f);
    CHECK(PlayerPrefs::GetString("a", "x") == "x");
    CHECK_FALSE(PlayerPrefs::HasKey("a"));
}

TEST_CASE("PlayerPrefs: another type gives the default")
{
    const PlayerPrefsGuard guard;
    PlayerPrefs::SetInt("a", 5);
    CHECK(PlayerPrefs::GetFloat("a", 2.0f) == 2.0f);
    CHECK(PlayerPrefs::GetString("a", "x") == "x");
    CHECK(PlayerPrefs::HasKey("a"));
}

TEST_CASE("PlayerPrefs: a new type replaces the old one")
{
    const PlayerPrefsGuard guard;
    PlayerPrefs::SetInt("a", 5);
    PlayerPrefs::SetString("a", "text");
    CHECK(PlayerPrefs::GetString("a") == "text");
    CHECK(PlayerPrefs::GetInt("a", 9) == 9);
}

TEST_CASE("PlayerPrefs: names are case sensitive and may be empty")
{
    const PlayerPrefsGuard guard;
    PlayerPrefs::SetInt("a", 1);
    PlayerPrefs::SetInt("A", 2);
    PlayerPrefs::SetInt("", 3);
    SUBCASE("メモリー")
    {
    }
    SUBCASE("読み直す")
    {
        SaveAndReload();
    }
    CHECK(PlayerPrefs::GetInt("a") == 1);
    CHECK(PlayerPrefs::GetInt("A") == 2);
    CHECK(PlayerPrefs::GetInt("") == 3);
}

TEST_CASE("PlayerPrefs: delete removes only the name")
{
    const PlayerPrefsGuard guard;
    PlayerPrefs::SetInt("a", 1);
    PlayerPrefs::SetInt("b", 2);
    PlayerPrefs::SetInt("c", 3);
    PlayerPrefs::DeleteKey("a");
    PlayerPrefs::DeleteKey("none");
    CHECK_FALSE(PlayerPrefs::HasKey("a"));
    CHECK(PlayerPrefs::GetInt("a", 7) == 7);
    CHECK(PlayerPrefs::GetInt("b") == 2);
    CHECK(PlayerPrefs::GetInt("c") == 3);

    PlayerPrefs::DeleteAll();
    CHECK_FALSE(PlayerPrefs::HasKey("b"));
    CHECK_FALSE(PlayerPrefs::HasKey("c"));
}

TEST_CASE("PlayerPrefs: a string stops at the null character")
{
    const PlayerPrefsGuard guard;
    PlayerPrefs::SetString("a", NULL_INSIDE);
    CHECK(PlayerPrefs::GetString("a") == "ab");
}

TEST_CASE("PlayerPrefs: a name stops at the null character")
{
    const PlayerPrefsGuard guard;
    PlayerPrefs::SetInt(NULL_INSIDE, 5);
    for (const std::string_view name : {std::string_view("ab"), NULL_INSIDE})
    {
        CHECK(PlayerPrefs::GetInt(name) == 5);
        CHECK(PlayerPrefs::HasKey(name));
    }
    PlayerPrefs::DeleteKey(NULL_INSIDE);
    CHECK_FALSE(PlayerPrefs::HasKey("ab"));
}

TEST_CASE("PlayerPrefs: values survive a reload")
{
    using Limits = std::numeric_limits<float>;
    const PlayerPrefsGuard guard;
    std::string long_text;
    for (int32_t count = 0; count < 2'000'000; ++count)
    {
        long_text += "あ";
    }
    PlayerPrefs::SetInt("min", std::numeric_limits<int32_t>::min());
    PlayerPrefs::SetInt("max", std::numeric_limits<int32_t>::max());
    PlayerPrefs::SetFloat("tenth", 0.1f);
    PlayerPrefs::SetFloat("nan", Limits::quiet_NaN());
    PlayerPrefs::SetFloat("infinity", Limits::infinity());
    PlayerPrefs::SetFloat("-infinity", -Limits::infinity());
    PlayerPrefs::SetFloat("-0", -0.0f);
    PlayerPrefs::SetFloat("denormal", Limits::denorm_min());
    PlayerPrefs::SetFloat("largest", Limits::max());
    PlayerPrefs::SetString("名前", "太郎\r\n\"次郎\"\t");
    PlayerPrefs::SetString("long", long_text);

    SaveAndReload();

    CHECK(PlayerPrefs::GetInt("min") == std::numeric_limits<int32_t>::min());
    CHECK(PlayerPrefs::GetInt("max") == std::numeric_limits<int32_t>::max());
    CHECK(PlayerPrefs::GetFloat("tenth") == 0.1f);
    CHECK(std::isnan(PlayerPrefs::GetFloat("nan")));
    CHECK(PlayerPrefs::GetFloat("infinity") == Limits::infinity());
    CHECK(PlayerPrefs::GetFloat("-infinity") == -Limits::infinity());
    CHECK(PlayerPrefs::GetFloat("-0", 1.0f) == 0.0f);
    CHECK(std::signbit(PlayerPrefs::GetFloat("-0")));
    CHECK(PlayerPrefs::GetFloat("denormal") == Limits::denorm_min());
    CHECK(PlayerPrefs::GetFloat("largest") == Limits::max());
    CHECK(PlayerPrefs::GetString("名前") == "太郎\r\n\"次郎\"\t");
    // 失敗したときに、長い文字列をログに出さない。
    CHECK((PlayerPrefs::GetString("long") == long_text));
}

TEST_CASE("PlayerPrefs: invalid UTF-8 is replaced when saved")
{
    const PlayerPrefsGuard guard;
    PlayerPrefs::SetString("a", "x\xFFy");
    SaveAndReload();
    CHECK(PlayerPrefs::GetString("a") == "x\xEF\xBF\xBDy");
}

TEST_CASE("PlayerPrefs: a leftover temporary file is ignored")
{
    const PlayerPrefsGuard guard;
    const auto path = PlaceFile(guard.GetPath(), R"({"a":{"int":5}})");
    SDEngine::Tests::WriteTextFile(path.native() + std::format(L".{}.tmp", GetCurrentProcessId()), R"({"a":{"in)");
    CHECK(PlayerPrefs::GetInt("a") == 5);
}

TEST_CASE("PlayerPrefs: a broken file starts empty with a warning")
{
    for (const std::string_view text : {R"({"a":{"int":5)", "", "[]"})
    {
        CAPTURE(text);
        const PlayerPrefsGuard guard;
        const auto path = PlaceFile(guard.GetPath(), text);
        const LogCapture logs;

        CHECK_FALSE(PlayerPrefs::HasKey("a"));
        CHECK(PlayerPrefs::Save().has_value());
        CHECK(SDEngine::Tests::ReadAllBytes(path) == text);

        PlayerPrefs::SetInt("a", 1);
        SaveAndReload();
        CHECK(PlayerPrefs::GetInt("a") == 1);
        CHECK(logs.warnings.size() == 1);
        CHECK(logs.errors.empty());
    }
}

TEST_CASE("PlayerPrefs: only the unreadable values are dropped")
{
    const PlayerPrefsGuard guard;
    PlaceFile(guard.GetPath(), R"({"good":{"int":5},"bad_text":{"int":"x"},"bad_plain":5,"bad_kind":{"bool":true},)"
                               R"("bad_two":{"int":1,"float":2},"bad_empty":{},"bad_range":{"int":2147483648}})");
    const LogCapture logs;

    CHECK(PlayerPrefs::GetInt("good") == 5);
    REQUIRE(logs.warnings.size() == 6);
    for (const std::string_view name : {"bad_text", "bad_plain", "bad_kind", "bad_two", "bad_empty", "bad_range"})
    {
        CAPTURE(name);
        CHECK_FALSE(PlayerPrefs::HasKey(name));
        CHECK(std::ranges::count_if(logs.warnings,
                                    [name](const std::string& message) { return message.ends_with(name); }) == 1);
    }

    PlayerPrefs::SetInt("new", 1);
    SaveAndReload();
    CHECK(PlayerPrefs::GetInt("good") == 5);
    CHECK(PlayerPrefs::GetInt("new") == 1);
    CHECK(logs.warnings.size() == 6);
}

TEST_CASE("PlayerPrefs: a file that cannot be opened is not overwritten")
{
    const PlayerPrefsGuard guard;
    const auto path = PlaceFile(guard.GetPath(), R"({"a":{"int":1},"b":{"int":2},"c":{"int":3}})");
    const std::string before = SDEngine::Tests::ReadAllBytes(path);
    const LogCapture logs;
    {
        const HeldFile held(path, 0);
        REQUIRE(held.IsOpen());
        CHECK(PlayerPrefs::GetInt("a") == 0);
        CHECK_FALSE(logs.errors.empty());
        PlayerPrefs::SetInt("a", 10);
        PlayerPrefs::DeleteKey("b");
        ReleasePlayerPrefs();
        CHECK(PlayerPrefs::GetInt("a") == 10);
    }
    CHECK_FALSE(PlayerPrefs::Save().has_value());
    CHECK(SDEngine::Tests::ReadAllBytes(path) == before);

    ReleasePlayerPrefs();
    CHECK(ReadJson(path) == nlohmann::json{{"a", Int(10)}, {"c", Int(3)}});
}

TEST_CASE("PlayerPrefs: delete all before the file is read again")
{
    const PlayerPrefsGuard guard;
    const auto path = PlaceFile(guard.GetPath(), R"({"a":{"int":1},"b":{"int":2},"c":{"int":3}})");
    {
        const HeldFile held(path, 0);
        REQUIRE(held.IsOpen());
        CHECK_FALSE(PlayerPrefs::HasKey("a"));
        PlayerPrefs::DeleteAll();
        PlayerPrefs::SetInt("d", 4);
    }
    ReleasePlayerPrefs();
    CHECK(ReadJson(path) == nlohmann::json{{"d", Int(4)}});
}

TEST_CASE("PlayerPrefs: a failed save returns the reason and logs an error")
{
    const PlayerPrefsGuard guard;
    SDEngine::Tests::WriteTextFile(guard.GetPath(), "file");
    PlayerPrefs::SetInt("a", 1);
    {
        const LogCapture logs;
        const auto saved = PlayerPrefs::Save();
        REQUIRE_FALSE(saved.has_value());
        CHECK_FALSE(saved.error().empty());
        CHECK_FALSE(logs.errors.empty());
    }
    CHECK(PlayerPrefs::GetInt("a") == 1);

    REQUIRE(std::filesystem::remove(guard.GetPath()));
    CHECK(PlayerPrefs::Save().has_value());
    CHECK(ReadJson(guard.GetPath() / FILE_NAME) == nlohmann::json{{"a", Int(1)}});
}

TEST_CASE("PlayerPrefs: values survive a failed release")
{
    const PlayerPrefsGuard guard;
    const auto path = PlaceFile(guard.GetPath(), R"({"a":{"int":1}})");
    CHECK(PlayerPrefs::GetInt("a") == 1);
    {
        const HeldFile held(path, FILE_SHARE_READ);
        REQUIRE(held.IsOpen());
        PlayerPrefs::SetInt("a", 2);
        ReleasePlayerPrefs();
        CHECK(PlayerPrefs::GetInt("a") == 2);
        CHECK(ReadJson(path) == nlohmann::json{{"a", Int(1)}});
    }
    ReleasePlayerPrefs();
    CHECK(ReadJson(path) == nlohmann::json{{"a", Int(2)}});
}

TEST_CASE("PlayerPrefs: an empty path does not touch the working folder")
{
    const PlayerPrefsGuard guard;
    const SDEngine::Tests::TemporaryDirectory working;
    constexpr std::string_view TEXT = R"({"a":{"int":9}})";
    const auto path = PlaceFile(working.GetPath(), TEXT);
    const CurrentPathGuard current(working.GetPath());
    SDEngine::Scene::DisablePersistentDataPath();
    const LogCapture logs;

    CHECK_FALSE(PlayerPrefs::Save().has_value());
    CHECK_FALSE(logs.errors.empty());
    CHECK(PlayerPrefs::GetInt("a") == 0);
    PlayerPrefs::SetInt("b", 1);
    CHECK_FALSE(PlayerPrefs::Save().has_value());
    CHECK(PlayerPrefs::GetInt("b") == 1);

    CHECK(SDEngine::Tests::ReadAllBytes(path) == TEXT);
    CHECK(std::distance(std::filesystem::directory_iterator(working.GetPath()),
                        std::filesystem::directory_iterator{}) == 1);
}

TEST_CASE("PlayerPrefs: values move to the folder after an empty path")
{
    const PlayerPrefsGuard guard;
    const SDEngine::Tests::TemporaryDirectory folder;
    const auto path = PlaceFile(folder.GetPath(), R"({"c":{"int":3}})");
    SDEngine::Scene::DisablePersistentDataPath();
    PlayerPrefs::SetInt("b", 1);
    ReleasePlayerPrefs();
    CHECK(PlayerPrefs::GetInt("b") == 1);

    SDEngine::Scene::SetPersistentDataPath(folder.GetPath());
    ReleasePlayerPrefs();
    CHECK(ReadJson(path) == nlohmann::json{{"b", Int(1)}, {"c", Int(3)}});
}

TEST_CASE("PlayerPrefs: a new folder is used after release")
{
    const PlayerPrefsGuard guard;
    const SDEngine::Tests::TemporaryDirectory other;
    const auto path_a = PlaceFile(guard.GetPath(), R"({"a":{"int":1}})");
    const auto path_b = PlaceFile(other.GetPath(), R"({"b":{"int":2}})");
    CHECK(PlayerPrefs::GetInt("a") == 1);
    PlayerPrefs::SetInt("a", 5);
    SDEngine::Scene::SetPersistentDataPath(other.GetPath());

    SUBCASE("前のフォルダに書ける")
    {
        CHECK(PlayerPrefs::Save().has_value());
        ReleasePlayerPrefs();
        CHECK(ReadJson(path_a) == nlohmann::json{{"a", Int(5)}});
        CHECK(ReadJson(path_b) == nlohmann::json{{"b", Int(2)}});
        CHECK_FALSE(PlayerPrefs::HasKey("a"));
        CHECK(PlayerPrefs::GetInt("b") == 2);
    }
    SUBCASE("前のフォルダに書けない")
    {
        const HeldFile held(path_a, FILE_SHARE_READ);
        REQUIRE(held.IsOpen());
        ReleasePlayerPrefs();
        ReleasePlayerPrefs();
        CHECK(ReadJson(path_a) == nlohmann::json{{"a", Int(1)}});
        CHECK(ReadJson(path_b) == nlohmann::json{{"a", Int(5)}, {"b", Int(2)}});
    }
}

TEST_CASE("PlayerPrefs: the guard clears values after a failed save")
{
    {
        const PlayerPrefsGuard guard;
        SDEngine::Scene::DisablePersistentDataPath();
        PlayerPrefs::SetInt("a", 1);
        CHECK_FALSE(PlayerPrefs::Save().has_value());
    }
    const PlayerPrefsGuard guard;
    CHECK_FALSE(PlayerPrefs::HasKey("a"));
}

TEST_CASE("PlayerPrefs: nothing is written when nothing changed")
{
    const PlayerPrefsGuard guard;
    const auto path = guard.GetPath() / FILE_NAME;
    std::function<void()> set;
    SUBCASE("読むだけ")
    {
        CHECK(PlayerPrefs::GetInt("a") == 0);
        PlayerPrefs::DeleteKey("a");
        PlayerPrefs::DeleteAll();
        CHECK(PlayerPrefs::Save().has_value());
        CHECK_FALSE(std::filesystem::exists(path));
        return;
    }
    SUBCASE("整数")
    {
        set = [] { PlayerPrefs::SetInt("a", 5); };
    }
    SUBCASE("小数")
    {
        set = [] { PlayerPrefs::SetFloat("a", 0.5f); };
    }
    SUBCASE("NaN")
    {
        set = [] { PlayerPrefs::SetFloat("a", std::numeric_limits<float>::quiet_NaN()); };
    }
    SUBCASE("文字列")
    {
        set = [] { PlayerPrefs::SetString("a", "x"); };
    }
    set();
    REQUIRE(PlayerPrefs::Save().has_value());
    REQUIRE(std::filesystem::exists(path));
    std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) - std::chrono::hours(1));
    const auto written = std::filesystem::last_write_time(path);

    set();
    CHECK(PlayerPrefs::Save().has_value());
    CHECK((std::filesystem::last_write_time(path) == written));
}

TEST_CASE("PlayerPrefs: releasing without use does not create the folder")
{
    const PlayerPrefsGuard guard;
    ReleasePlayerPrefs();
    CHECK_FALSE(std::filesystem::exists(guard.GetPath()));
}

TEST_CASE("PlayerPrefs: a change to negative zero is written")
{
    const PlayerPrefsGuard guard;
    PlayerPrefs::SetFloat("a", 0.0f);
    REQUIRE(PlayerPrefs::Save().has_value());
    PlayerPrefs::SetFloat("a", -0.0f);
    SaveAndReload();
    CHECK(PlayerPrefs::GetFloat("a", 1.0f) == 0.0f);
    CHECK(std::signbit(PlayerPrefs::GetFloat("a")));
}

TEST_CASE("PlayerPrefs: stopping play writes the values")
{
    const PlayerPrefsGuard guard;
    const auto path = guard.GetPath() / FILE_NAME;
    const auto schedule = SDEngine::Scene::BuildSchedule(std::span<const SDEngine::Scene::SystemDesc>{});
    REQUIRE(schedule.has_value());
    SDEngine::TaskScheduler scheduler;
    SDEngine::Scene::Scene scene;
    SDEngine::Scene::SystemRunner runner(*schedule);
    SDEngine::Scene::PlayController controller;
    const auto run_frame = [&] {
        scheduler.BeginFrame();
        runner.Run(scene, controller.BeginFrame(), 1.0f / 60.0f);
    };

    controller.SetState(SDEngine::Scene::PlayState::Playing);
    run_frame();
    PlayerPrefs::SetInt("a", 5);
    run_frame();
    CHECK_FALSE(std::filesystem::exists(path));

    controller.SetState(SDEngine::Scene::PlayState::Stopped);
    run_frame();
    CHECK(ReadJson(path) == nlohmann::json{{"a", Int(5)}});

    controller.SetState(SDEngine::Scene::PlayState::Playing);
    run_frame();
    CHECK(PlayerPrefs::GetInt("a") == 5);
}

TEST_CASE("PlayerPrefs: get and set do not allocate")
{
    const PlayerPrefsGuard guard;
    // 短い文字列の最適化に入らない長さの名前にする。
    constexpr std::string_view INT_NAME = "a name longer than the small string buffer (int)";
    constexpr std::string_view FLOAT_NAME = "a name longer than the small string buffer (float)";
    PlayerPrefs::SetInt(INT_NAME, -1);
    PlayerPrefs::SetFloat(FLOAT_NAME, 0.5f);

    int32_t mismatch_count = 0;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t index = 0; index < 100; ++index)
    {
        PlayerPrefs::SetInt(INT_NAME, index);
        mismatch_count += PlayerPrefs::GetInt(INT_NAME) == index ? 0 : 1;
        mismatch_count += PlayerPrefs::GetFloat(FLOAT_NAME) == 0.5f ? 0 : 1;
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    CHECK(mismatch_count == 0);
}

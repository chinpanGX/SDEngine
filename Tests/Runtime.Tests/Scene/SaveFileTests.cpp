#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include <windows.h>

#include "Common/HeldFile.h"
#include "Common/SaveFileGuard.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "Core/Reflection/Reflect.h"
#include "Scene/Application.h"
#include "Scene/SaveFile.h"

using SDEngine::Scene::SaveErrorCode;
using SDEngine::Scene::SaveFile;
using SDEngine::Tests::HeldFile;
using SDEngine::Tests::ReadAllBytes;
using SDEngine::Tests::SaveFileGuard;
using SDEngine::Tests::WriteTextFile;

namespace
{
    constexpr uint64_t MAX_SIZE = 64ull * 1024 * 1024;

    struct SfInner
    {
        float x = 1.5f;
        [[nodiscard]] bool operator==(const SfInner&) const = default;
    };
    SDENGINE_STRUCT(SfInner, SDENGINE_FIELD(x))

    struct SfAll
    {
        int32_t count = 10;
        std::string name = "n";
        SfInner inner;
        std::vector<int32_t> numbers{1, 2};
        std::vector<SfInner> inners{};
        std::vector<std::string> names{};
        [[nodiscard]] bool operator==(const SfAll&) const = default;
    };
    SDENGINE_STRUCT(SfAll, SDENGINE_FIELD(count), SDENGINE_FIELD(name), SDENGINE_FIELD(inner), SDENGINE_FIELD(numbers),
                    SDENGINE_FIELD(inners), SDENGINE_FIELD(names))

    struct SfCount
    {
        int32_t count = 10;
    };
    SDENGINE_STRUCT(SfCount, SDENGINE_FIELD(count))

    // SfCount の項目の種類を変えた、次の版。
    struct SfCountText
    {
        std::string count = "t";
    };
    SDENGINE_STRUCT(SfCountText, SDENGINE_FIELD(count))

    struct SfPair
    {
        int32_t first = 10;
        int32_t second = 20;
    };
    SDENGINE_STRUCT(SfPair, SDENGINE_FIELD(first), SDENGINE_FIELD(second))

    struct SfReal
    {
        float value = 1.0f;
    };
    SDENGINE_STRUCT(SfReal, SDENGINE_FIELD(value))

    struct SfNothing
    {
    };
    SDENGINE_STRUCT(SfNothing)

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

        // 前に調べたあとに出た分だけを見る。
        void CheckCounts(uint64_t warning_count, uint64_t error_count)
        {
            CHECK(this->warnings.size() == warning_count);
            CHECK(this->errors.size() == error_count);
            this->warnings.clear();
            this->errors.clear();
        }
    };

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

    std::string CountText(int32_t count)
    {
        return std::format(R"({{"version":1,"savedAt":1798761600,"data":{{"count":{}}}}})", count);
    }

    std::string Padded(std::string text, uint64_t size)
    {
        text.resize(size, ' ');
        return text;
    }

    void Place(const std::filesystem::path& file, std::string_view text)
    {
        std::filesystem::create_directories(file.parent_path());
        WriteTextFile(file, text);
    }

    // 読めないときは、どのテストの値とも違う値を返す。
    int32_t ReadCount(std::string_view name = "a")
    {
        const auto save = SaveFile::Read<SfCount>(name);
        return save ? save->value.count : -999;
    }

    template <typename T>
        requires std::default_initializable<T>
    void CheckFails(const SDEngine::Result<T, SDEngine::Scene::SaveError>& result, SaveErrorCode code)
    {
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().code == code);
        CHECK_FALSE(result.error().message.empty());
    }

    void CheckFails(const SDEngine::Result<void, SDEngine::Scene::SaveError>& result, SaveErrorCode code)
    {
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().code == code);
        CHECK_FALSE(result.error().message.empty());
    }

    bool HasTemporaryFile(const std::filesystem::path& folder)
    {
        for (const auto& entry : std::filesystem::directory_iterator(folder))
        {
            if (entry.path().extension() == ".tmp")
            {
                return true;
            }
        }
        return false;
    }

    struct BrokenFile
    {
        std::string_view label;
        std::string text;
    };

    std::vector<BrokenFile> MakeBrokenFiles()
    {
        const std::string good = CountText(2);
        return {
            {"途中で切れた", good.substr(0, good.size() / 2)},
            {"空", ""},
            {"配列", "[]"},
            {"data が無い", R"({"version":1,"savedAt":1798761600})"},
            {"version が文字列", R"({"version":"1","savedAt":1798761600,"data":{"count":2}})"},
            {"version が 32 bit の外", R"({"version":4294967297,"savedAt":1798761600,"data":{"count":2}})"},
            {"savedAt が無い", R"({"version":1,"data":{"count":2}})"},
            {"項目の種類が違う", R"({"version":1,"savedAt":1798761600,"data":{"count":"2"}})"},
            {"大きすぎる", Padded(good, MAX_SIZE + 1)},
        };
    }
}

TEST_CASE("SaveFile: written values are read")
{
    const SaveFileGuard guard;
    LogCapture logs;
    SfAll value{.count = 3,
                .name = "勇者",
                .inner = {2.25f},
                .numbers = {7, 8, 9},
                .inners = {{0.5f}, {-4.0f}},
                .names = {"", "b"}};
    REQUIRE(SaveFile::Write("Slot 1", value).has_value());
    auto save = SaveFile::Read<SfAll>("Slot 1");
    REQUIRE(save.has_value());
    CHECK(save->value == value);

    value.count = 4;
    value.numbers.clear();
    REQUIRE(SaveFile::Write("Slot 1", value).has_value());
    save = SaveFile::Read<SfAll>("Slot 1");
    REQUIRE(save.has_value());
    CHECK(save->value == value);
    logs.CheckCounts(0, 0);
}

TEST_CASE("SaveFile: invalid UTF-8 in a value is replaced")
{
    const SaveFileGuard guard;
    LogCapture logs;
    const std::string invalid = "a\xFF"
                                "b";
    REQUIRE(SaveFile::Write("a", SfAll{.name = invalid, .names = {invalid}}).has_value());
    const auto save = SaveFile::Read<SfAll>("a");
    REQUIRE(save.has_value());
    const std::string replaced = "a\xEF\xBF\xBD"
                                 "b";
    CHECK(save->value.name == replaced);
    CHECK(save->value.names == std::vector<std::string>{replaced});
    logs.CheckCounts(0, 0);
}

TEST_CASE("SaveFile: list, exists and delete agree")
{
    const SaveFileGuard guard;
    LogCapture logs;
    CHECK(SaveFile::List().empty());
    for (const std::string_view name : {"b", "a", "日本 1", "a"})
    {
        REQUIRE(SaveFile::Write(name, SfCount{}).has_value());
    }
    REQUIRE(std::filesystem::exists(guard.GetBackup("a")));
    WriteTextFile(guard.GetPath() / "x.json.1.tmp", "");
    WriteTextFile(guard.GetPath() / "memo.txt", "");
    std::filesystem::create_directory(guard.GetPath() / "d.json");

    CHECK(SaveFile::List() == std::vector<std::string>{"a", "b", "日本 1"});
    CHECK(SaveFile::Exists("a"));
    CHECK(SaveFile::Exists("日本 1"));
    CHECK_FALSE(SaveFile::Exists("d"));
    CHECK_FALSE(SaveFile::Exists("x"));

    CHECK(SaveFile::Delete("a").has_value());
    CHECK(SaveFile::List() == std::vector<std::string>{"b", "日本 1"});
    CHECK_FALSE(std::filesystem::exists(guard.GetFile("a")));
    CHECK_FALSE(std::filesystem::exists(guard.GetBackup("a")));
    CHECK_FALSE(SaveFile::Exists("a"));
    CHECK(SaveFile::Exists("b"));
    CheckFails(SaveFile::Delete("a"), SaveErrorCode::NotFound);
    CheckFails(SaveFile::Read<SfCount>("a"), SaveErrorCode::NotFound);
    logs.CheckCounts(0, 0);
}

TEST_CASE("SaveFile: list compares names like Windows")
{
    const SaveFileGuard guard;
    LogCapture logs;
    for (const std::string_view name : {"a", "B", "C", "d", "É"})
    {
        Place(guard.GetFile(name), CountText(1));
    }
    for (const std::string_view name : {"c", "D", "é"})
    {
        Place(guard.GetBackup(name), CountText(1));
    }
    CHECK(SaveFile::List() == std::vector<std::string>{"a", "B", "C", "d", "É"});
    logs.CheckCounts(0, 0);
}

TEST_CASE("SaveFile: a failed delete keeps the current save")
{
    const SaveFileGuard guard;
    LogCapture logs;
    Place(guard.GetFile("a"), CountText(2));
    Place(guard.GetBackup("a"), CountText(1));
    bool is_backup_held = false;
    SUBCASE(".bak を消せない")
    {
        is_backup_held = true;
    }
    SUBCASE(".json を消せない")
    {
    }
    {
        const HeldFile held(is_backup_held ? guard.GetBackup("a") : guard.GetFile("a"), FILE_SHARE_READ);
        REQUIRE(held.IsOpen());
        CheckFails(SaveFile::Delete("a"), SaveErrorCode::Io);
    }
    logs.CheckCounts(0, 1);
    CHECK(std::filesystem::exists(guard.GetFile("a")));
    CHECK(std::filesystem::exists(guard.GetBackup("a")) == is_backup_held);
    CHECK(ReadCount() == 2);
}

TEST_CASE("SaveFile: a stop after each step leaves a readable save")
{
    struct Stop
    {
        std::string current;
        std::string backup;
        std::string temporary;
        int32_t expected = 0;
    };
    const std::string old_save = CountText(1);
    const std::string new_save = CountText(2);
    const std::array<Stop, 4> stops = {{
        {old_save, "", new_save.substr(0, 20), 1},
        {old_save, "", new_save, 1},
        {"", old_save, new_save, 1},
        {new_save, old_save, "", 2},
    }};
    for (const Stop& stop : stops)
    {
        for (const bool has_older_backup : {false, true})
        {
            CAPTURE(stop.current);
            CAPTURE(stop.temporary);
            CAPTURE(has_older_backup);
            const SaveFileGuard guard;
            const std::filesystem::path temporary = guard.GetPath() / "a.json.1.tmp";
            if (has_older_backup)
            {
                Place(guard.GetBackup("a"), CountText(0));
            }
            if (!stop.current.empty())
            {
                Place(guard.GetFile("a"), stop.current);
            }
            if (!stop.backup.empty())
            {
                Place(guard.GetBackup("a"), stop.backup);
            }
            if (!stop.temporary.empty())
            {
                Place(temporary, stop.temporary);
            }

            CHECK(ReadCount() == stop.expected);
            CHECK(SaveFile::Exists("a"));
            CHECK(SaveFile::List() == std::vector<std::string>{"a"});
            CHECK(SaveFile::Write("a", SfCount{3}).has_value());
            CHECK(ReadCount() == 3);
        }
    }
}

TEST_CASE("SaveFile: broken files fall back to the backup")
{
    for (const BrokenFile& broken : MakeBrokenFiles())
    {
        CAPTURE(broken.label);
        const SaveFileGuard guard;
        LogCapture logs;
        Place(guard.GetFile("a"), broken.text);
        Place(guard.GetBackup("a"), CountText(1));
        CHECK(ReadCount() == 1);
        logs.CheckCounts(1, 0);
    }
}

TEST_CASE("SaveFile: a file of exactly 64 MB is read")
{
    const SaveFileGuard guard;
    LogCapture logs;
    Place(guard.GetFile("a"), Padded(CountText(2), MAX_SIZE));
    Place(guard.GetBackup("a"), CountText(1));
    CHECK(ReadCount() == 2);
    logs.CheckCounts(0, 0);
}

TEST_CASE("SaveFile: broken files without a backup fail")
{
    for (const BrokenFile& broken : MakeBrokenFiles())
    {
        CAPTURE(broken.label);
        const SaveFileGuard guard;
        LogCapture logs;
        Place(guard.GetFile("a"), broken.text);
        CheckFails(SaveFile::Read<SfCount>("a"), SaveErrorCode::Broken);
        logs.CheckCounts(1, 0);

        Place(guard.GetBackup("a"), broken.text);
        CheckFails(SaveFile::Read<SfCount>("a"), SaveErrorCode::Broken);
        logs.CheckCounts(1, 0);

        std::filesystem::remove(guard.GetFile("a"));
        CheckFails(SaveFile::Read<SfCount>("a"), SaveErrorCode::Broken);
        logs.CheckCounts(1, 0);
    }
}

TEST_CASE("SaveFile: a half-read value is not mixed with the backup")
{
    const SaveFileGuard guard;
    Place(guard.GetFile("a"), R"({"version":1,"savedAt":1,"data":{"first":1,"second":"x"}})");
    Place(guard.GetBackup("a"), R"({"version":1,"savedAt":1,"data":{"second":2}})");
    const auto save = SaveFile::Read<SfPair>("a");
    REQUIRE(save.has_value());
    CHECK(save->value.first == 10);
    CHECK(save->value.second == 2);
}

TEST_CASE("SaveFile: a broken file does not replace a good backup")
{
    const SaveFileGuard guard;
    LogCapture logs;
    std::string current;
    SUBCASE("途中で切れた")
    {
        current = CountText(5).substr(0, 30);
    }
    SUBCASE("項目の種類が違う")
    {
        current = R"({"version":1,"savedAt":1798761600,"data":{"count":"5"}})";
    }
    Place(guard.GetFile("a"), current);
    Place(guard.GetBackup("a"), CountText(1));
    CHECK(SaveFile::Write("a", SfCount{2}, 1).has_value());
    logs.CheckCounts(0, 0);
    CHECK(ReadCount() == 2);
    CHECK(ReadAllBytes(guard.GetBackup("a")) == CountText(1));

    WriteTextFile(guard.GetFile("a"), ReadAllBytes(guard.GetFile("a")).substr(0, 30));
    CHECK(ReadCount() == 1);
    logs.CheckCounts(1, 0);
}

TEST_CASE("SaveFile: a save of an older version becomes the backup")
{
    const SaveFileGuard guard;
    LogCapture logs;
    REQUIRE(SaveFile::Write("a", SfCount{5}, 1).has_value());
    const std::string older = ReadAllBytes(guard.GetFile("a"));
    Place(guard.GetBackup("a"), R"({"version":2,"savedAt":1,"data":{"count":"1"}})");

    CHECK(SaveFile::Write("a", SfCountText{"2"}, 2).has_value());
    logs.CheckCounts(0, 0);
    CHECK(ReadAllBytes(guard.GetBackup("a")) == older);

    std::filesystem::remove(guard.GetFile("a"));
    const auto save = SaveFile::Read<SfCount>("a");
    REQUIRE(save.has_value());
    CHECK(save->value.count == 5);
    CHECK(save->version == 1);
    logs.CheckCounts(1, 0);
}

TEST_CASE("SaveFile: bad names are refused")
{
    const SaveFileGuard guard;
    LogCapture logs;
    const std::vector<std::string> names = {"",
                                            ".",
                                            "..",
                                            "../a",
                                            "a\\b",
                                            "a/b",
                                            "C:",
                                            "C:a",
                                            "a:b",
                                            "CON",
                                            "con",
                                            "CON ",
                                            "NUL",
                                            "COM1",
                                            "LPT9",
                                            "a.b",
                                            "a*",
                                            "a\nb",
                                            std::string("a\0b", 3),
                                            "：",
                                            "a\xFF"};
    for (const std::string& name : names)
    {
        CAPTURE(name);
        CheckFails(SaveFile::Write(name, SfCount{}), SaveErrorCode::InvalidName);
        logs.CheckCounts(0, 1);
        CheckFails(SaveFile::Read<SfCount>(name), SaveErrorCode::InvalidName);
        logs.CheckCounts(0, 1);
        CheckFails(SaveFile::Delete(name), SaveErrorCode::InvalidName);
        logs.CheckCounts(0, 1);
        CHECK_FALSE(SaveFile::Exists(name));
        logs.CheckCounts(0, 0);
    }
    CHECK_FALSE(std::filesystem::exists(guard.GetPath().parent_path()));
}

TEST_CASE("SaveFile: good names are accepted")
{
    const SaveFileGuard guard;
    LogCapture logs;
    for (const std::string_view name : {"Slot 1", "a-b_c", "日本語", "データ", "CONSOLE", "COM10"})
    {
        CAPTURE(name);
        CHECK(SaveFile::Write(name, SfCount{6}).has_value());
        CHECK(ReadCount(name) == 6);
        CHECK(SaveFile::List() == std::vector<std::string>{std::string(name)});
        CHECK(SaveFile::Delete(name).has_value());
    }
    logs.CheckCounts(0, 0);
}

TEST_CASE("SaveFile: a failed write keeps the previous save")
{
    const SaveFileGuard guard;
    LogCapture logs;
    std::string previous = CountText(2);
    SUBCASE("置き換えられない")
    {
        Place(guard.GetFile("a"), previous);
        Place(guard.GetBackup("a"), CountText(1));
        const HeldFile held(guard.GetFile("a"), FILE_SHARE_READ);
        REQUIRE(held.IsOpen());
        CheckFails(SaveFile::Write("a", SfCount{3}), SaveErrorCode::Io);
    }
    SUBCASE("開けない")
    {
        Place(guard.GetFile("a"), previous);
        Place(guard.GetBackup("a"), CountText(1));
        const HeldFile held(guard.GetFile("a"), 0);
        REQUIRE(held.IsOpen());
        CheckFails(SaveFile::Write("a", SfCount{3}), SaveErrorCode::Io);
    }
    SUBCASE("NaN")
    {
        previous = R"({"version":1,"savedAt":1,"data":{"value":2.0,"count":2}})";
        Place(guard.GetFile("a"), previous);
        Place(guard.GetBackup("a"), CountText(1));
        CheckFails(SaveFile::Write("a", SfReal{std::numeric_limits<float>::quiet_NaN()}), SaveErrorCode::BadValue);
    }
    SUBCASE("大きすぎる")
    {
        Place(guard.GetFile("a"), previous);
        Place(guard.GetBackup("a"), CountText(1));
        CheckFails(SaveFile::Write("a", SfCountText{std::string(MAX_SIZE, 'x')}), SaveErrorCode::BadValue);
    }
    logs.CheckCounts(0, 1);
    CHECK(ReadAllBytes(guard.GetFile("a")) == previous);
    CHECK(ReadAllBytes(guard.GetBackup("a")) == CountText(1));
    CHECK(ReadCount() == 2);
    CHECK_FALSE(HasTemporaryFile(guard.GetPath()));
}

TEST_CASE("SaveFile: an unwritable folder is an error")
{
    const SaveFileGuard guard;
    LogCapture logs;
    Place(guard.GetPath(), "file");
    CheckFails(SaveFile::Write("a", SfCount{}), SaveErrorCode::Io);
    logs.CheckCounts(0, 1);
    CHECK(SaveFile::List().empty());
    logs.CheckCounts(0, 1);
}

TEST_CASE("SaveFile: a locked file is not treated as broken")
{
    const SaveFileGuard guard;
    LogCapture logs;
    Place(guard.GetFile("a"), CountText(2));
    Place(guard.GetBackup("a"), CountText(1));
    {
        const HeldFile held(guard.GetFile("a"), 0);
        REQUIRE(held.IsOpen());
        CheckFails(SaveFile::Read<SfCount>("a"), SaveErrorCode::Io);
    }
    logs.CheckCounts(0, 1);

    std::filesystem::remove(guard.GetFile("a"));
    const HeldFile held(guard.GetBackup("a"), 0);
    REQUIRE(held.IsOpen());
    CheckFails(SaveFile::Read<SfCount>("a"), SaveErrorCode::Io);
    logs.CheckCounts(0, 1);
}

TEST_CASE("SaveFile: an empty path does not touch the working folder")
{
    const SaveFileGuard guard;
    const SDEngine::Tests::TemporaryDirectory working;
    const CurrentPathGuard current(working.GetPath());
    LogCapture logs;
    SDEngine::Scene::DisablePersistentDataPath();

    CheckFails(SaveFile::Write("a", SfCount{}), SaveErrorCode::Io);
    // 1 行は、空のパスを返した GetPersistentDataPath が初めの 1 回だけ出す。
    logs.CheckCounts(0, 2);
    CheckFails(SaveFile::Read<SfCount>("a"), SaveErrorCode::Io);
    logs.CheckCounts(0, 1);
    CheckFails(SaveFile::Delete("a"), SaveErrorCode::Io);
    logs.CheckCounts(0, 1);
    CHECK_FALSE(SaveFile::Exists("a"));
    CHECK(SaveFile::List().empty());
    logs.CheckCounts(0, 0);
    CHECK(std::filesystem::is_empty(working.GetPath()));
}

TEST_CASE("SaveFile: version and time are read")
{
    const SaveFileGuard guard;
    const auto check = [](int32_t version, const std::function<bool()>& write) {
        const auto before = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        REQUIRE(write());
        const auto after = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        const auto save = SaveFile::Read<SfCount>("a");
        REQUIRE(save.has_value());
        CHECK(save->version == version);
        CHECK(save->saved_at.time_since_epoch().count() >= before.time_since_epoch().count());
        CHECK(save->saved_at.time_since_epoch().count() <= after.time_since_epoch().count());
    };
    check(1, [] { return SaveFile::Write("a", SfCount{}).has_value(); });
    check(7, [] { return SaveFile::Write("a", SfCount{}, 7).has_value(); });
    check(-1, [] { return SaveFile::Write("a", SfCount{}, -1).has_value(); });

    Place(guard.GetFile("a"), CountText(1));
    const auto save = SaveFile::Read<SfCount>("a");
    REQUIRE(save.has_value());
    CHECK(save->saved_at.time_since_epoch().count() == 1798761600);
}

TEST_CASE("SaveFile: an older struct can be read by its version")
{
    const SaveFileGuard guard;
    REQUIRE(SaveFile::Write("a", SfCount{5}, 1).has_value());
    CheckFails(SaveFile::Read<SfCountText>("a"), SaveErrorCode::Broken);
    const auto nothing = SaveFile::Read<SfNothing>("a");
    REQUIRE(nothing.has_value());
    CHECK(nothing->version == 1);
    CHECK(ReadCount() == 5);
}

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <windows.h>

#include "Common/PersistentDataGuard.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "Scene/Application.h"

namespace
{
    using SDEngine::LogLevel;
    using SDEngine::Scene::Application;
    using SDEngine::Scene::MakePersistentDataPath;
    using SDEngine::Tests::PersistentDataGuard;
    using SDEngine::Tests::TemporaryDirectory;

    const std::filesystem::path ROOT = "C:/root";

    std::filesystem::path GetTemporaryRoot()
    {
        return std::filesystem::temp_directory_path() / "SDEngine" / "PersistentData";
    }

    std::filesystem::path GetOwnTemporaryPath()
    {
        return GetTemporaryRoot() / std::to_string(GetCurrentProcessId());
    }

    struct DefaultPathReset
    {
        ~DefaultPathReset()
        {
            SDEngine::Scene::SetPersistentDataPath({});
        }
    };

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

TEST_CASE("Application: the path is root, company, product")
{
    CHECK(MakePersistentDataPath(ROOT, "会社", "Game 1") == ROOT / "会社" / "Game 1");
}

TEST_CASE("Application: characters a folder cannot use become underscores")
{
    CHECK(MakePersistentDataPath(ROOT, "会社", R"(a.b<c>d:e"f/g\h|i?j*k)") == ROOT / "会社" / "a_b_c_d_e_f_g_h_i_j_k");
    CHECK(MakePersistentDataPath(ROOT, R"(a.b<c>d:e"f/g\h|i?j*k)", "Game") == ROOT / "a_b_c_d_e_f_g_h_i_j_k" / "Game");
    CHECK(MakePersistentDataPath(ROOT, "会社", "CON.txt") == ROOT / "会社" / "CON_txt");
    CHECK(MakePersistentDataPath(ROOT, "会社", "a..") == ROOT / "会社" / "a__");
    CHECK(MakePersistentDataPath(ROOT, "会社", "...") == ROOT / "会社" / "___");
}

TEST_CASE("Application: an empty or one character name skips the folder")
{
    for (const std::string_view name : {"", ".", "/", " "})
    {
        CAPTURE(name);
        CHECK(MakePersistentDataPath(ROOT, name, "Game") == ROOT / "Game");
        CHECK(MakePersistentDataPath(ROOT, "会社", name) == ROOT / "会社");
    }
    CHECK(MakePersistentDataPath(ROOT, "\\", "Game") == ROOT / "_" / "Game");
    CHECK(MakePersistentDataPath(ROOT, "会社", "\\") == ROOT / "会社" / "_");
}

TEST_CASE("Application: a name that cannot be a folder gives an empty path")
{
    for (const std::string_view name : {"CON", "con", "NUL", "COM1", "a ", "a\tb"})
    {
        CAPTURE(name);
        CHECK_FALSE(MakePersistentDataPath(ROOT, name, "Game").has_value());
        CHECK_FALSE(MakePersistentDataPath(ROOT, "会社", name).has_value());
    }

    const DefaultPathReset reset;
    SDEngine::Scene::RemoveTemporaryDataPath();
    const LogCounter errors(LogLevel::Error);
    SDEngine::Scene::DisablePersistentDataPath();
    CHECK(Application::GetPersistentDataPath().empty());
    CHECK(Application::GetPersistentDataPath().empty());
    CHECK(errors.count == 1);
    CHECK_FALSE(std::filesystem::exists(GetOwnTemporaryPath()));
}

TEST_CASE("Application: the path never leaves the root")
{
    for (const std::string_view name : {"..", "../..", "C:", "\\\\server"})
    {
        CAPTURE(name);
        const auto path = MakePersistentDataPath(ROOT, name, name);
        REQUIRE(path.has_value());
        const std::filesystem::path relative = path->lexically_relative(ROOT);
        CHECK_FALSE(relative.empty());
        CHECK(std::ranges::find(relative, std::filesystem::path("..")) == relative.end());
    }
}

TEST_CASE("Application: the folder is created on the first call")
{
    const PersistentDataGuard guard;
    CHECK_FALSE(std::filesystem::exists(guard.GetPath()));
    CHECK(Application::GetPersistentDataPath() == guard.GetPath());
    CHECK(std::filesystem::is_directory(guard.GetPath()));
}

TEST_CASE("Application: a path that cannot be created is an error once")
{
    const PersistentDataGuard guard;
    SDEngine::Tests::WriteTextFile(guard.GetPath(), "x");
    const LogCounter errors(LogLevel::Error);
    CHECK(Application::GetPersistentDataPath() == guard.GetPath());
    CHECK(Application::GetPersistentDataPath() == guard.GetPath());
    CHECK(errors.count == 1);

    std::filesystem::remove(guard.GetPath());
    CHECK(Application::GetPersistentDataPath() == guard.GetPath());
    CHECK(std::filesystem::is_directory(guard.GetPath()));
}

TEST_CASE("Application: a new path starts counting again")
{
    const TemporaryDirectory directory;
    const DefaultPathReset reset;
    SDEngine::Tests::WriteTextFile(directory.GetPath() / "c", "x");
    SDEngine::Tests::WriteTextFile(directory.GetPath() / "d", "x");
    const LogCounter errors(LogLevel::Error);
    const auto count_errors = [&errors]() {
        const uint32_t before = errors.count;
        static_cast<void>(Application::GetPersistentDataPath());
        static_cast<void>(Application::GetPersistentDataPath());
        return errors.count - before;
    };

    for (const char* const name : {"a", "b"})
    {
        CAPTURE(name);
        SDEngine::Scene::SetPersistentDataPath(directory.GetPath() / name);
        CHECK(count_errors() == 0);
        CHECK(std::filesystem::is_directory(directory.GetPath() / name));
    }
    for (const char* const name : {"c", "d"})
    {
        CAPTURE(name);
        SDEngine::Scene::SetPersistentDataPath(directory.GetPath() / name);
        CHECK(count_errors() == 1);
    }
    SDEngine::Scene::DisablePersistentDataPath();
    CHECK(count_errors() == 1);
    SDEngine::Scene::DisablePersistentDataPath();
    CHECK(count_errors() == 1);
}

TEST_CASE("Application: the default is a temporary folder and is removed")
{
    SDEngine::Scene::SetPersistentDataPath({});
    const std::filesystem::path path = Application::GetPersistentDataPath();
    CHECK(path == GetOwnTemporaryPath());
    CHECK(std::filesystem::is_directory(path));
    SDEngine::Scene::RemoveTemporaryDataPath();
    CHECK_FALSE(std::filesystem::exists(path));
    CHECK(Application::GetPersistentDataPath() == path);
    CHECK(std::filesystem::is_directory(path));
}

TEST_CASE("Application: a chosen folder is not removed")
{
    const PersistentDataGuard guard;
    static_cast<void>(Application::GetPersistentDataPath());
    SDEngine::Scene::RemoveTemporaryDataPath();
    CHECK(std::filesystem::is_directory(guard.GetPath()));
}

TEST_CASE("Application: leftovers of a killed process are removed")
{
    SDEngine::Scene::RemoveTemporaryDataPath();
    // Windows のプロセス ID は、この値にならない。
    const std::filesystem::path leftover = GetTemporaryRoot() / "4294967292";
    std::filesystem::create_directories(leftover);
    SDEngine::Tests::WriteTextFile(leftover / "a.txt", "x");

    SDEngine::Scene::SetPersistentDataPath({});
    const std::filesystem::path path = Application::GetPersistentDataPath();
    CHECK_FALSE(std::filesystem::exists(leftover));
    CHECK(path == GetOwnTemporaryPath());
    CHECK(std::filesystem::is_directory(path));
}

TEST_CASE("Application: a temporary folder in use is a warning, not an exception")
{
    SDEngine::Scene::SetPersistentDataPath({});
    const std::filesystem::path path = Application::GetPersistentDataPath();
    std::ofstream stream(path / "a.txt");
    REQUIRE(stream.is_open());
    const LogCounter warnings(LogLevel::Warning);
    CHECK_NOTHROW(SDEngine::Scene::RemoveTemporaryDataPath());
    CHECK(warnings.count == 1);
    CHECK(std::filesystem::exists(path));

    stream.close();
    SDEngine::Scene::RemoveTemporaryDataPath();
    CHECK_FALSE(std::filesystem::exists(path));
    CHECK(warnings.count == 1);
}

// エディタ（C#）も同じ表を読む。2 つの言語で、同じ名前が同じフォルダになることを確かめる。
TEST_CASE("Application: the shared name table")
{
    const std::filesystem::path file =
        SDEngine::Tests::FindRepositoryRoot() / "Tests" / "Data" / "PersistentDataPath" / "names.json";
    const nlohmann::json rows = nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(file)).at("rows");
    CHECK(rows.size() == 41);
    for (const nlohmann::json& row : rows)
    {
        const auto company = row.at("company").get<std::string>();
        const auto product = row.at("product").get<std::string>();
        CAPTURE(company);
        CAPTURE(product);
        const auto path = MakePersistentDataPath(ROOT, company, product);
        if (row.at("path").is_null())
        {
            CHECK_FALSE(path.has_value());
            continue;
        }
        const auto relative = row.at("path").get<std::string>();
        REQUIRE(path.has_value());
        // 空のパスをつなぐと、末尾に区切りが付く。
        CHECK(
            *path ==
            (relative.empty() ? ROOT : ROOT / std::filesystem::path(std::u8string(relative.begin(), relative.end()))));
    }
}

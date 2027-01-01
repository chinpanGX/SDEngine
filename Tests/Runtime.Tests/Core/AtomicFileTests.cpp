#include <filesystem>
#include <format>
#include <iterator>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "Common/HeldFile.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Core/AtomicFile.h"

namespace
{
    int64_t CountFiles(const std::filesystem::path& directory)
    {
        return std::distance(std::filesystem::directory_iterator(directory), std::filesystem::directory_iterator{});
    }
}

TEST_CASE("AtomicFile: writes a new file and replaces an old one")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "設定.json";
    SUBCASE("無い")
    {
    }
    SUBCASE("ある")
    {
        SDEngine::Tests::WriteTextFile(path, "old and longer");
    }

    CHECK(SDEngine::WriteFileAtomically(path, "new\n").has_value());

    CHECK(SDEngine::Tests::ReadAllBytes(path) == "new\n");
    CHECK(CountFiles(directory.GetPath()) == 1);
}

TEST_CASE("AtomicFile: a failed replace keeps the old content")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "a.json";
    SDEngine::Tests::WriteTextFile(path, "old");
    {
        const SDEngine::Tests::HeldFile held(path, 0);
        REQUIRE(held.IsOpen());
        CHECK_FALSE(SDEngine::WriteFileAtomically(path, "new").has_value());
    }
    CHECK(SDEngine::Tests::ReadAllBytes(path) == "old");
    CHECK(CountFiles(directory.GetPath()) == 1);
}

TEST_CASE("AtomicFile: a missing folder is a failure")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto folder = directory.GetPath() / "none";
    const auto written = SDEngine::WriteFileAtomically(folder / "a.json", "new");
    REQUIRE_FALSE(written.has_value());
    CHECK(written.error() == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND));
    CHECK_FALSE(std::filesystem::exists(folder));
}

TEST_CASE("AtomicFile: the previous file becomes the backup")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "a.json";
    const auto backup = directory.GetPath() / "a.json.bak";
    SDEngine::Tests::WriteTextFile(backup, "0");
    std::string expected_backup = "0";
    SUBCASE("無い")
    {
    }
    SUBCASE("ある")
    {
        SDEngine::Tests::WriteTextFile(path, "1");
        expected_backup = "1";
    }

    CHECK(SDEngine::WriteFileAtomically(path, "2", backup).has_value());

    CHECK(SDEngine::Tests::ReadAllBytes(path) == "2");
    CHECK(SDEngine::Tests::ReadAllBytes(backup) == expected_backup);
    CHECK(CountFiles(directory.GetPath()) == 2);
}

TEST_CASE("AtomicFile: the backup is kept when the temporary file cannot be written")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "a.json";
    const auto backup = directory.GetPath() / "a.json.bak";
    SDEngine::Tests::WriteTextFile(path, "1");
    SDEngine::Tests::WriteTextFile(backup, "0");
    std::filesystem::create_directory(directory.GetPath() / std::format("a.json.{}.tmp", GetCurrentProcessId()));

    CHECK_FALSE(SDEngine::WriteFileAtomically(path, "2", backup).has_value());

    CHECK(SDEngine::Tests::ReadAllBytes(path) == "1");
    CHECK(SDEngine::Tests::ReadAllBytes(backup) == "0");
}

TEST_CASE("AtomicFile: the whole file is read up to the limit")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const auto path = directory.GetPath() / "a.txt";
    SDEngine::Tests::WriteTextFile(path, "abc");

    const auto whole = SDEngine::ReadWholeFile(path);
    REQUIRE(whole.has_value());
    CHECK(whole->value_or("") == "abc");
    const auto limited = SDEngine::ReadWholeFile(path, 3);
    REQUIRE(limited.has_value());
    CHECK(limited->value_or("") == "abc");
    const auto too_large = SDEngine::ReadWholeFile(path, 2);
    REQUIRE_FALSE(too_large.has_value());
    CHECK(too_large.error() == HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
    const auto missing = SDEngine::ReadWholeFile(directory.GetPath() / "none.txt");
    REQUIRE(missing.has_value());
    CHECK_FALSE(missing->has_value());

    const SDEngine::Tests::HeldFile held(path, 0);
    REQUIRE(held.IsOpen());
    const auto locked = SDEngine::ReadWholeFile(path);
    REQUIRE_FALSE(locked.has_value());
    CHECK(locked.error() == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION));
}

#include <filesystem>
#include <iterator>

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

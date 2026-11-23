#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TemporaryDirectory.h"
#include "Core/FileWatcher.h"

namespace
{
    // 2 秒まで TakeChangedPaths() を繰り返し、path が届いたら真を返す。
    bool WaitForPath(SDEngine::FileWatcher& watcher, const std::string& expected_key)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline)
        {
            for (const auto& path : watcher.TakeChangedPaths())
            {
                if (SDEngine::NormalizePathKey(path) == expected_key)
                {
                    return true;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }
}

TEST_CASE("FileWatcher reports a file written in the watched folder")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto file = directory.GetPath() / "Watched.hlsl";
    SDEngine::Tests::WriteTextFile(file, "first");

    auto watcher = SDEngine::FileWatcher::Create(directory.GetPath());
    REQUIRE(watcher.has_value());
    SDEngine::Tests::WriteTextFile(file, "second");

    CHECK(WaitForPath(**watcher, SDEngine::NormalizePathKey(file.string())));
}

TEST_CASE("FileWatcher reports a file written in a subfolder")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto sub_directory = directory.GetPath() / "Common";
    std::filesystem::create_directories(sub_directory);
    auto watcher = SDEngine::FileWatcher::Create(directory.GetPath());
    REQUIRE(watcher.has_value());

    const auto file = sub_directory / "Include.hlsli";
    SDEngine::Tests::WriteTextFile(file, "float4 value;");

    CHECK(WaitForPath(**watcher, SDEngine::NormalizePathKey(file.string())));
}

TEST_CASE("FileWatcher reports the same file only once until it is taken")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto file = directory.GetPath() / "Twice.hlsl";
    auto watcher = SDEngine::FileWatcher::Create(directory.GetPath());
    REQUIRE(watcher.has_value());

    SDEngine::Tests::WriteTextFile(file, "one");
    SDEngine::Tests::WriteTextFile(file, "two");
    SDEngine::Tests::WriteTextFile(file, "three");
    // 変更が届き終えるのを待つ。
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    const auto changed = (*watcher)->TakeChangedPaths();
    const auto key = SDEngine::NormalizePathKey(file.string());
    const auto count = std::ranges::count_if(
        changed, [&key](const std::string& path) { return SDEngine::NormalizePathKey(path) == key; });
    CHECK(count == 1);
    CHECK((*watcher)->TakeChangedPaths().empty());
}

TEST_CASE("FileWatcher fails for a folder that does not exist")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto watcher = SDEngine::FileWatcher::Create(directory.GetPath() / "missing");
    CHECK_FALSE(watcher.has_value());
}

TEST_CASE("NormalizePathKey ignores case and separators")
{
    CHECK(SDEngine::NormalizePathKey("C:\\Dir\\File.HLSL") == SDEngine::NormalizePathKey("c:/dir/./file.hlsl"));
}

TEST_CASE("FileWatcher reports a deleted file and the old name of a renamed file as removed")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto deleted = directory.GetPath() / "Deleted.txt";
    const auto renamed = directory.GetPath() / "Before.txt";
    SDEngine::Tests::WriteTextFile(deleted, "a");
    SDEngine::Tests::WriteTextFile(renamed, "b");
    auto watcher = SDEngine::FileWatcher::Create(directory.GetPath());
    REQUIRE(watcher.has_value());

    std::filesystem::remove(deleted);
    std::filesystem::rename(renamed, directory.GetPath() / "After.txt");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    const auto removed = (*watcher)->TakeRemovedPaths();
    std::vector<std::string> keys;
    for (const auto& path : removed)
    {
        keys.push_back(SDEngine::NormalizePathKey(path));
    }
    CHECK(std::ranges::find(keys, SDEngine::NormalizePathKey(deleted.string())) != keys.end());
    CHECK(std::ranges::find(keys, SDEngine::NormalizePathKey(renamed.string())) != keys.end());
    CHECK((*watcher)->TakeRemovedPaths().empty());
}

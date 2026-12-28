#include <filesystem>
#include <string>

#include <doctest/doctest.h>

#include <windows.h>

#include "Common/TemporaryDirectory.h"
#include "Core/ExitedProcessFolders.h"

TEST_CASE("ExitedProcessFolders: only folders of exited processes are removed")
{
    // Windows のプロセス ID は、この値にならない。
    constexpr const char* UNUSED_PROCESS_ID = "4294967292";
    const SDEngine::Tests::TemporaryDirectory directory;
    const std::filesystem::path& root = directory.GetPath();
    const std::string kept[] = {std::to_string(GetCurrentProcessId()), std::string(UNUSED_PROCESS_ID) + "a", "other"};
    std::filesystem::create_directories(root / UNUSED_PROCESS_ID);
    SDEngine::Tests::WriteTextFile(root / UNUSED_PROCESS_ID / "file.txt", "x");
    for (const std::string& name : kept)
    {
        std::filesystem::create_directories(root / name);
        SDEngine::Tests::WriteTextFile(root / name / "file.txt", "x");
    }

    SDEngine::RemoveFoldersOfExitedProcesses(root);

    CHECK_FALSE(std::filesystem::exists(root / UNUSED_PROCESS_ID));
    for (const std::string& name : kept)
    {
        CAPTURE(name);
        CHECK(std::filesystem::exists(root / name / "file.txt"));
    }
    CHECK_NOTHROW(SDEngine::RemoveFoldersOfExitedProcesses(root / "missing"));
}

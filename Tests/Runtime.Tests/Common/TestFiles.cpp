#include "Common/TestFiles.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>

#include <windows.h>

#include "Core/Assert.h"

namespace SDEngine::Tests
{
    namespace
    {
        std::filesystem::path GetTestExePath()
        {
            std::array<char, 1024> exe_path{};
            const DWORD length = GetModuleFileNameA(nullptr, exe_path.data(), static_cast<DWORD>(exe_path.size()));
            Check(length > 0 && length < exe_path.size(), "テストの exe のパスを取れなかった");
            return std::filesystem::path(exe_path.data());
        }
    }

    std::filesystem::path FindRepositoryRoot()
    {
        std::filesystem::path current = GetTestExePath().parent_path();
        while (true)
        {
            if (std::filesystem::exists(current / "SDEngine.slnx"))
            {
                return current;
            }
            Check(current.has_parent_path() && current.parent_path() != current,
                  "リポジトリの直下（SDEngine.slnx）が見つからない");
            current = current.parent_path();
        }
    }

    std::string ReadAllBytes(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    std::filesystem::path MakeTemporaryDirectory()
    {
        // プロセスの番号と通し番号で、別のプロセスや前の実行の残りとぶつからない名前にする。
        static std::atomic<uint32_t> counter = 0;
        const std::filesystem::path directory =
            std::filesystem::temp_directory_path() /
            std::format("sdengine-tests-{}-{}", GetCurrentProcessId(), counter.fetch_add(1));
        std::filesystem::remove_all(directory);
        std::filesystem::create_directories(directory);
        return directory;
    }

    std::span<const std::byte> AsBytes(const std::string& text)
    {
        return std::as_bytes(std::span(text));
    }

    std::filesystem::path RuntimeExePath()
    {
        const std::filesystem::path test_exe = GetTestExePath();
        const std::string configuration = test_exe.parent_path().filename().string();
        return test_exe.parent_path().parent_path().parent_path() / "bin" / configuration / "Runtime.exe";
    }
}

#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <windows.h>
#include <bcrypt.h>

#include <doctest/doctest.h>

#pragma comment(lib, "bcrypt.lib")

namespace
{
    std::string ReadFile(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        REQUIRE(stream.good());
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    std::string Sha256Hex(const std::string& bytes)
    {
        std::array<uint8_t, 32> hash = {};
        const NTSTATUS status =
            BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
                       static_cast<ULONG>(bytes.size()), hash.data(), static_cast<ULONG>(hash.size()));
        REQUIRE(status >= 0);
        std::string hex;
        for (const uint8_t value : hash)
        {
            hex += std::format("{:02x}", value);
        }
        return hex;
    }

    std::string Trim(std::string text)
    {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos)
        {
            return {};
        }
        return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    }

    // 作業用の文書（work/）は入れ子の別リポジトリで、worktree には無い。無ければ main の作業ツリーの work/ を返す。
    std::filesystem::path FindWorkDirectory(const std::filesystem::path& root)
    {
        if (std::filesystem::is_directory(root / "work"))
        {
            return root / "work";
        }
        // worktree の .git は「gitdir: <main>/.git/worktrees/<名前>」と書かれたファイル。
        const std::string prefix = "gitdir: ";
        std::string git_file;
        if (std::filesystem::is_regular_file(root / ".git"))
        {
            git_file = Trim(ReadFile(root / ".git"));
        }
        if (git_file.starts_with(prefix))
        {
            const std::u8string git_directory(reinterpret_cast<const char8_t*>(git_file.data() + prefix.size()),
                                              git_file.size() - prefix.size());
            return std::filesystem::path(git_directory).parent_path().parent_path().parent_path() / "work";
        }
        return root / "work";
    }

    std::string ReadLastRowHash(const std::string& document)
    {
        const auto heading = document.find("### 3.9");
        REQUIRE(heading != std::string::npos);
        std::string last_row;
        size_t position = document.find('\n', heading);
        while (position != std::string::npos)
        {
            const size_t start = position + 1;
            const size_t end = document.find('\n', start);
            const std::string line = document.substr(start, end == std::string::npos ? end : end - start);
            if (line.starts_with("|"))
            {
                last_row = line;
            }
            else if (!last_row.empty())
            {
                break;
            }
            position = end;
        }
        REQUIRE_FALSE(last_row.empty());
        const auto trimmed = Trim(last_row);
        const auto end_bar = trimmed.find_last_of('|', trimmed.size() - 2);
        REQUIRE(end_bar != std::string::npos);
        return Trim(trimmed.substr(end_bar + 1, trimmed.size() - end_bar - 2));
    }
}

// 許容値を黙って変えられないようにする。変えたら、先に許容値の定義を見直す。
TEST_CASE("tolerances.json matches the hash in the last row of the change history")
{
    const std::filesystem::path tests_directory(SDENGINE_TESTS_DIR);
    const auto actual = Sha256Hex(ReadFile(tests_directory / "tolerances.json"));
    const auto document = FindWorkDirectory(tests_directory.parent_path()) / u8"仕様書" / u8"品質" / u8"40_検証.md";
    // work/ が無い環境では、記録と比べられないので失敗にする（work/README.md の手順で clone する）。
    REQUIRE_MESSAGE(std::filesystem::is_regular_file(document),
                    "work/ is missing. Clone it as work/README.md says: ", document.generic_string());
    const auto recorded = ReadLastRowHash(ReadFile(document));
    CHECK(actual == recorded);
}

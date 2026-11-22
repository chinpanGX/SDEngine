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

    // SHA-256 を 16 進の小文字で返す。
    std::string Sha256Hex(const std::string& bytes)
    {
        std::array<uint8_t, 32> hash = {};
        const NTSTATUS status = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                                           reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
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
        const auto first = text.find_first_not_of(" \t\r");
        if (first == std::string::npos)
        {
            return {};
        }
        return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
    }

    // 40_検証 §3.9 の表の、最後の行の最後の列。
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

// 許容値を黙って変えられないようにする（FR-TST-05、D-TST-04）。変えたら、先に 40_検証 §3.7 と §3.9 を書き換える。
TEST_CASE("tolerances.json matches the hash in the last row of the change history")
{
    const std::filesystem::path tests_directory(SDENGINE_TESTS_DIR);
    const auto actual = Sha256Hex(ReadFile(tests_directory / "tolerances.json"));
    const auto recorded =
        ReadLastRowHash(ReadFile(tests_directory.parent_path() / "docs" / "仕様書" / "品質" / "40_検証.md"));
    CHECK(actual == recorded);
}
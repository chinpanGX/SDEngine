#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/Hash64.h"

namespace
{
    nlohmann::json ReadVectors()
    {
        const std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() /
                                                               "Tests/Data/Protocol/hash64_vectors.json");
        REQUIRE_FALSE(text.empty());
        return nlohmann::json::parse(text);
    }

    std::vector<std::byte> FromHex(const std::string& hex)
    {
        std::vector<std::byte> bytes;
        for (uint32_t index = 0; index + 1 < hex.size(); index += 2)
        {
            bytes.push_back(static_cast<std::byte>(std::stoul(hex.substr(index, 2), nullptr, 16)));
        }
        return bytes;
    }

    uint64_t FromHex64(const std::string& hex)
    {
        return std::stoull(hex, nullptr, 16);
    }
}

TEST_CASE("Hash64 matches the shared test vectors")
{
    const nlohmann::json vectors = ReadVectors();
    REQUIRE(vectors["hash64"].size() >= 5);
    for (const auto& vector : vectors["hash64"])
    {
        const std::string hex = vector["bytes"].get<std::string>();
        CAPTURE(hex);
        const std::vector<std::byte> bytes = FromHex(hex);
        CHECK(SDEngine::FormatHash(SDEngine::Hash64(bytes)) == vector["hash64"].get<std::string>());
    }
}

TEST_CASE("Mix64 matches the shared test vectors")
{
    const nlohmann::json vectors = ReadVectors();
    REQUIRE(vectors["mix64"].size() >= 3);
    for (const auto& vector : vectors["mix64"])
    {
        const std::string input = vector["input"].get<std::string>();
        CAPTURE(input);
        CHECK(SDEngine::FormatHash(SDEngine::Mix64(FromHex64(input))) == vector["mix64"].get<std::string>());
    }
}

TEST_CASE("Hash64 of a string is the Hash64 of its bytes, and FormatHash writes 16 lowercase hex digits")
{
    const std::string text = "foobar";
    CHECK(SDEngine::Hash64(std::string_view(text)) == SDEngine::Hash64(SDEngine::Tests::AsBytes(text)));
    CHECK(SDEngine::FormatHash(0x1) == "0000000000000001");
    CHECK(SDEngine::FormatHash(0xABCDEF0123456789ull) == "abcdef0123456789");
}

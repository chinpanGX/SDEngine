#include <ostream>
#include <cstdint>
#include <ranges>
#include <string_view>
#include <unordered_set>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Guid.h"

TEST_CASE("Guid round-trips through the 32 lowercase hex digit form")
{
    constexpr std::string_view TEXT = "0123456789abcdef0123456789abcdef";
    const auto guid = SDEngine::Guid::Parse(TEXT);
    REQUIRE(guid.has_value());
    CHECK(guid->ToString() == TEXT);
    CHECK_FALSE(SDEngine::Guid::Parse("0123456789ABCDEF").has_value());                     // 桁が足りない
    CHECK_FALSE(SDEngine::Guid::Parse("01234567-89ab-cdef-0123-456789abcdef").has_value()); // ハイフンは使わない
}

TEST_CASE("Guid keeps the bytes in the order of the text form")
{
    const auto guid = SDEngine::Guid::Parse("000102030405060708090a0b0c0d0e0f");
    REQUIRE(guid.has_value());
    const auto bytes = guid->GetBytes();
    REQUIRE(bytes.size() == SDEngine::Guid::BYTE_COUNT);
    for (const auto& [index, value] : std::views::enumerate(bytes))
    {
        CHECK(value == static_cast<uint8_t>(index));
    }
}

TEST_CASE("Guid rejects text that is not 32 lowercase hex digits")
{
    CHECK_FALSE(SDEngine::Guid::Parse("").has_value());
    CHECK_FALSE(SDEngine::Guid::Parse("0123456789abcdef0123456789abcde").has_value());   // 31 桁
    CHECK_FALSE(SDEngine::Guid::Parse("0123456789abcdef0123456789abcdef0").has_value()); // 33 桁
    CHECK_FALSE(SDEngine::Guid::Parse("0123456789abcdef0123456789abcdeg").has_value());  // 16 進でない
    CHECK_FALSE(SDEngine::Guid::Parse("0123456789ABCDEF0123456789ABCDEF").has_value());  // 大文字は使わない
}

TEST_CASE("Guid compares and hashes by value")
{
    const SDEngine::Guid first = SDEngine::Tests::TestGuid(1);
    const SDEngine::Guid second = SDEngine::Tests::TestGuid(2);
    CHECK(first == SDEngine::Tests::TestGuid(1));
    CHECK(first != second);
    CHECK(first < second);
    CHECK(SDEngine::Guid{} < first);

    std::unordered_set<SDEngine::Guid, SDEngine::GuidHash> set;
    set.insert(first);
    set.insert(second);
    set.insert(SDEngine::Tests::TestGuid(1));
    CHECK(set.size() == 2);
}

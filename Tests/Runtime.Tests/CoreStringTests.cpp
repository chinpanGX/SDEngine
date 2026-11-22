#include <cstdint>
#include <functional>
#include <ostream> // doctest が文字列の比較結果を表示するのに要る
#include <string>
#include <string_view>
#include <unordered_map>

#include <doctest/doctest.h>

#include "Core/StringConversion.h"
#include "Core/StringHash.h"

TEST_CASE("ToWide and ToUtf8 convert Japanese text both ways")
{
    CHECK(SDEngine::ToWide("日本語のパス") == L"日本語のパス");
    CHECK(SDEngine::ToUtf8(L"日本語のパス") == "日本語のパス");
}

TEST_CASE("ToWide and ToUtf8 keep characters outside the BMP (surrogate pairs)")
{
    CHECK(SDEngine::ToUtf8(SDEngine::ToWide("😀")) == "😀");
    CHECK(SDEngine::ToWide("😀").size() == 2);
}

TEST_CASE("ToWide and ToUtf8 return empty strings for empty input")
{
    CHECK(SDEngine::ToWide("").empty());
    CHECK(SDEngine::ToUtf8(L"").empty());
}

TEST_CASE("ToWide and ToUtf8 keep embedded null characters")
{
    using namespace std::string_view_literals;
    CHECK(SDEngine::ToWide("a\0b"sv) == L"a\0b"sv);
    CHECK(SDEngine::ToUtf8(L"a\0b"sv) == "a\0b"sv);
}

TEST_CASE("ToWide and ToUtf8 replace invalid sequences with U+FFFD")
{
    CHECK(SDEngine::ToWide("\xff") == L"\xFFFD");
    CHECK(SDEngine::ToUtf8(std::wstring(1, static_cast<wchar_t>(0xD800))) == "\xEF\xBF\xBD");
}

TEST_CASE("StringHash hashes like std::hash<std::string_view>")
{
    const SDEngine::StringHash hash;
    CHECK(hash("abc") == std::hash<std::string_view>{}("abc"));
    CHECK(hash("abc") != hash("abd"));
}

TEST_CASE("StringHash lets unordered_map find with string_view")
{
    CHECK(requires { typename SDEngine::StringHash::is_transparent; });

    std::unordered_map<std::string, int32_t, SDEngine::StringHash, std::equal_to<>> map;
    map.emplace("Player", 1);

    const std::string_view key = "Player";
    const auto found = map.find(key);
    REQUIRE(found != map.end());
    CHECK(found->second == 1);
    CHECK(map.find(std::string_view("Enemy")) == map.end());
}

#include <cstdint>
#include <ostream> // doctest が比較結果を表示するのに要る
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Core/TextBoundary.h"

namespace
{
    using SDEngine::FindCharacterBoundaries;
    using SDEngine::FindNextCharacter;
    using SDEngine::FindPreviousCharacter;
    using SDEngine::FindWord;
    using SDEngine::TextRange;

    // 「か」と結合用の濁点。合成済みの「が」とは違う並び。
    constexpr std::string_view COMBINED_GA = "か\u3099";
    static_assert(COMBINED_GA.size() == 6);

    struct BoundaryCase
    {
        std::string text;
        std::vector<uint32_t> boundaries;
    };
}

TEST_CASE("text boundary: characters")
{
    const std::vector<BoundaryCase> cases = {
        {"a𠮷b", {0, 1, 5, 6}},
        {"x" + std::string(COMBINED_GA) + "y", {0, 1, 7, 8}},
        {"か\n\u3099", {0, 3, 4, 7}},
        {"", {0}},
        {"a\xFF"
         "b",
         {0, 1, 2, 3}},
    };
    for (const BoundaryCase& item : cases)
    {
        CAPTURE(item.text);
        std::vector<uint32_t> boundaries = {99};
        FindCharacterBoundaries(item.text, boundaries);
        CHECK(boundaries == item.boundaries);
    }
}

TEST_CASE("text boundary: words")
{
    const std::vector<BoundaryCase> cases = {
        {"hello world", {0, 5, 6, 11}},
        {"今日は良い天気です。", {0, 6, 9, 15, 21, 27, 30}},
        {"カタカナとabc", {0, 12, 15, 18}},
        {"a\xFF"
         "b",
         {0, 1, 2, 3}},
    };
    for (const BoundaryCase& item : cases)
    {
        CAPTURE(item.text);
        const uint32_t last = static_cast<uint32_t>(item.boundaries.size()) - 1;
        for (uint32_t index = 0; index < last; ++index)
        {
            CAPTURE(index);
            CHECK(FindWord(item.text, item.boundaries[index]) ==
                  TextRange{item.boundaries[index], item.boundaries[index + 1]});
        }
        CHECK(FindWord(item.text, item.boundaries[last]) ==
              TextRange{item.boundaries[last - 1], item.boundaries[last]});
    }
    CHECK(FindWord("", 0) == TextRange{0, 0});
}

TEST_CASE("text boundary: next and previous")
{
    constexpr std::string_view TEXT = "a𠮷b";
    CHECK(FindNextCharacter(TEXT, 0) == 1);
    CHECK(FindNextCharacter(TEXT, 1) == 5);
    CHECK(FindNextCharacter(TEXT, 3) == 5);
    CHECK(FindNextCharacter(TEXT, 5) == 6);
    CHECK(FindNextCharacter(TEXT, 6) == 6);

    CHECK(FindPreviousCharacter(TEXT, 6) == 5);
    CHECK(FindPreviousCharacter(TEXT, 5) == 1);
    CHECK(FindPreviousCharacter(TEXT, 3) == 1);
    CHECK(FindPreviousCharacter(TEXT, 1) == 0);
    CHECK(FindPreviousCharacter(TEXT, 0) == 0);
}

TEST_CASE("text boundary: empty text")
{
    for (const uint32_t offset : {0u, 9u})
    {
        CAPTURE(offset);
        CHECK(FindNextCharacter("", offset) == 0);
        CHECK(FindPreviousCharacter("", offset) == 0);
        CHECK(FindWord("", offset) == TextRange{0, 0});
    }
    std::vector<uint32_t> boundaries;
    FindCharacterBoundaries("", boundaries);
    CHECK(boundaries == std::vector<uint32_t>{0});
}

TEST_CASE("text boundary: offset past the end")
{
    const std::string text = "x" + std::string(COMBINED_GA);
    CHECK(FindNextCharacter(text, 99) == 7);
    CHECK(FindPreviousCharacter(text, 99) == 1);
    CHECK(FindWord("hello world", 99) == TextRange{6, 11});
}

TEST_CASE("text boundary: invalid utf-8")
{
    constexpr std::string_view TEXT = "a\xFF"
                                      "b";
    std::vector<uint32_t> boundaries;
    FindCharacterBoundaries(TEXT, boundaries);
    CHECK(boundaries == std::vector<uint32_t>{0, 1, 2, 3});
    CHECK(FindNextCharacter(TEXT, 1) == 2);
    CHECK(FindPreviousCharacter(TEXT, 2) == 1);
    CHECK(FindWord(TEXT, 1) == TextRange{1, 2});
}

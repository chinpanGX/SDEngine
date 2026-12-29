#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Font/TextCaretMap.h"
#include "Common/TestCaretMaps.h"

namespace
{
    using SDEngine::Float2;
    using SDEngine::Asset::FindCharacterAt;
    using SDEngine::Asset::FindNearestCaret;
    using SDEngine::Asset::GetCaretRect;
    using SDEngine::Asset::TextCaretMap;
    using SDEngine::Asset::TextCaretPosition;
    using SDEngine::Asset::TextCaretRect;

    void CheckRect(const TextCaretRect& rect, float x, float top, float bottom)
    {
        CHECK(rect.x == x);
        CHECK(rect.top == top);
        CHECK(rect.bottom == bottom);
    }

    void CheckLineChoice(const TextCaretMap& map, float y, uint32_t offset)
    {
        CAPTURE(y);
        CHECK(FindNearestCaret(map, {0, y}) == TextCaretPosition{offset, false});
        CHECK(FindCharacterAt(map, {0, y}) == offset);
    }
}

TEST_CASE("caret map: nearest stop")
{
    const TextCaretMap map = TestCaretMaps::Wrapped();
    CHECK(FindNearestCaret(map, {14, 30}) == TextCaretPosition{1, false});
    CHECK(FindNearestCaret(map, {16, 30}) == TextCaretPosition{2, true});
    CHECK(FindNearestCaret(map, {-5, 30}) == TextCaretPosition{0, false});
    CHECK(FindNearestCaret(map, {99, 30}) == TextCaretPosition{2, true});
    CHECK(FindNearestCaret(map, {4, 10}) == TextCaretPosition{2, false});
    CHECK(FindNearestCaret(map, {0, 99}) == TextCaretPosition{0, false});
    CHECK(FindNearestCaret(map, {0, -9}) == TextCaretPosition{2, false});
}

TEST_CASE("caret map: nearest stop at the same distance")
{
    const TextCaretMap map = TestCaretMaps::Wrapped();
    CHECK(FindNearestCaret(map, {5, 30}) == TextCaretPosition{1, false});
    CHECK(FindNearestCaret(map, {15, 30}) == TextCaretPosition{2, true});
    CHECK(FindNearestCaret(map, {5, 10}) == TextCaretPosition{3, false});
    CHECK(FindNearestCaret(map, {0, 20}) == TextCaretPosition{0, false});
}

TEST_CASE("caret map: line between the lines")
{
    TextCaretMap gap = TestCaretMaps::Wrapped();
    gap.lines[0].bottom = 25;
    gap.lines[1].top = 15;
    CheckLineChoice(gap, 21, 0);
    CheckLineChoice(gap, 20, 0);
    CheckLineChoice(gap, 19, 2);

    TextCaretMap overlap = TestCaretMaps::Wrapped();
    overlap.lines[0].bottom = 15;
    overlap.lines[1].top = 25;
    CheckLineChoice(overlap, 24, 0);
    CheckLineChoice(overlap, 20, 0);
    CheckLineChoice(overlap, 16, 0);
    CheckLineChoice(overlap, 14, 2);
}

TEST_CASE("caret map: wrapped offset has two places")
{
    const TextCaretMap map = TestCaretMaps::Wrapped();
    CheckRect(GetCaretRect(map, {2, true}), 20, 40, 20);
    CheckRect(GetCaretRect(map, {2, false}), 0, 20, 0);
}

TEST_CASE("caret map: character under the point")
{
    const TextCaretMap map = TestCaretMaps::Wrapped();
    CHECK(FindCharacterAt(map, {14, 30}) == 1);
    CHECK(FindCharacterAt(map, {16, 30}) == 1);
    CHECK(FindCharacterAt(map, {99, 30}) == 1);
    CHECK(FindCharacterAt(map, {4, 10}) == 2);
    CHECK(FindCharacterAt(map, {10, 30}) == 1);
    CHECK(FindCharacterAt(map, {15, 30}) == 1);
    CHECK(FindCharacterAt(map, {20, 30}) == 1);
    CHECK(FindCharacterAt(map, {-5, 30}) == 0);
    CHECK(FindCharacterAt(map, {0, 20}) == 0);
}

TEST_CASE("caret map: empty text")
{
    const TextCaretMap map = TestCaretMaps::Make({{{0, 0}}});
    for (const Float2 point : {Float2{0, 10}, Float2{-5, 99}, Float2{50, -9}})
    {
        CHECK(FindNearestCaret(map, point) == TextCaretPosition{0, false});
        CHECK(FindCharacterAt(map, point) == 0);
    }
}

TEST_CASE("caret map: no lines")
{
    const TextCaretMap map;
    CheckRect(GetCaretRect(map, {3, true}), 0, 0, 0);
    CheckRect(GetCaretRect(map, {3, false}), 0, 0, 0);
    CHECK(FindNearestCaret(map, {10, 10}) == TextCaretPosition{0, false});
    CHECK(FindCharacterAt(map, {10, 10}) == 0);
}

TEST_CASE("caret map: offset outside the stops")
{
    const TextCaretMap map = TestCaretMaps::Wrapped();
    CheckRect(GetCaretRect(map, {9, true}), 20, 20, 0);
    CheckRect(GetCaretRect(map, {9, false}), 20, 20, 0);
    CheckRect(GetCaretRect(map, {1, true}), 10, 40, 20);

    const TextCaretMap sparse = TestCaretMaps::Make({{{0, 0}, {3, 10}}});
    CHECK(GetCaretRect(sparse, {1, false}).x == 0.0f);
}

#pragma once

#include <cstdint>
#include <vector>

#include "Core/Math.h"

namespace SDEngine::Asset
{
    // 座標は枠の左下が原点で、Y が上。
    // offset は、編集する文字列の UTF-8 のバイトの位置（伏せた文字の位置ではない）。
    struct TextCaretStop
    {
        uint32_t offset = 0;
        float x = 0.0f;
    };

    struct TextCaretLine
    {
        // stops の添字。両方を含む。1 行に 1 つ以上ある。
        uint32_t first = 0;
        uint32_t last = 0;
        float top = 0.0f;
        float bottom = 0.0f;
    };

    // stops は offset の小さい順、lines は上から順に並べる。1 行の中の x は、左から順に並べる。
    struct TextCaretMap
    {
        std::vector<TextCaretStop> stops;
        std::vector<TextCaretLine> lines;
    };

    struct TextCaretPosition
    {
        uint32_t offset = 0;
        // 折り返しの所は、前の行の終わりと次の行の頭が同じ位置になる。真なら、前の行の終わりに置く。
        bool at_line_end = false;
        [[nodiscard]] bool operator==(const TextCaretPosition&) const = default;
    };

    struct TextCaretRect
    {
        float x = 0.0f;
        float top = 0.0f;
        float bottom = 0.0f;
    };

    // 位置が stops に無ければ、その前の一番近い stop（前に無ければ最初の stop）を使う。行が無ければ、全部 0。
    [[nodiscard]] TextCaretRect GetCaretRect(const TextCaretMap& map, TextCaretPosition position) noexcept;

    // 行が無ければ、位置 0。
    [[nodiscard]] TextCaretPosition FindNearestCaret(const TextCaretMap& map, Float2 point) noexcept;

    // point の下にある字の頭の位置。行の右の外なら、その行の最後の字。語の選択に使う。行が無ければ 0。
    [[nodiscard]] uint32_t FindCharacterAt(const TextCaretMap& map, Float2 point) noexcept;

    // position のある行の添字。map には 1 行以上あること。
    [[nodiscard]] uint32_t FindCaretLine(const TextCaretMap& map, TextCaretPosition position) noexcept;

    // line の行の中で、横の位置が一番近い所。同じ距離なら後の方。line は map にある行の添字であること。
    [[nodiscard]] TextCaretPosition FindNearestCaretInLine(const TextCaretMap& map, uint32_t line, float x) noexcept;
}

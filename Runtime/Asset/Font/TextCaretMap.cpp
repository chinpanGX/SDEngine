#include "pch.h"

#include "Asset/Font/TextCaretMap.h"

namespace SDEngine::Asset
{
    namespace
    {
        [[nodiscard]] uint32_t FindStop(const TextCaretMap& map, TextCaretPosition position) noexcept
        {
            const auto after = std::ranges::upper_bound(map.stops, position.offset, {}, &TextCaretStop::offset);
            if (after == map.stops.begin())
            {
                return 0;
            }
            auto stop = std::prev(after);
            if (position.at_line_end && stop->offset == position.offset)
            {
                stop = std::ranges::lower_bound(map.stops, position.offset, {}, &TextCaretStop::offset);
            }
            return static_cast<uint32_t>(stop - map.stops.begin());
        }

        [[nodiscard]] uint32_t FindLineOfStop(const TextCaretMap& map, uint32_t stop) noexcept
        {
            const auto line = std::ranges::lower_bound(map.lines, stop, {}, &TextCaretLine::last);
            return static_cast<uint32_t>(line - map.lines.begin());
        }

        [[nodiscard]] float GetVerticalDistance(const TextCaretLine& line, float y) noexcept
        {
            return std::max({y - line.top, line.bottom - y, 0.0f});
        }

        [[nodiscard]] uint32_t FindNearestLine(const TextCaretMap& map, float y) noexcept
        {
            const auto line = std::ranges::min_element(
                map.lines, {}, [y](const TextCaretLine& item) { return GetVerticalDistance(item, y); });
            return static_cast<uint32_t>(line - map.lines.begin());
        }
    }

    TextCaretRect GetCaretRect(const TextCaretMap& map, TextCaretPosition position) noexcept
    {
        if (map.lines.empty())
        {
            return {};
        }
        const uint32_t stop = FindStop(map, position);
        const TextCaretLine& line = map.lines[FindLineOfStop(map, stop)];
        return {map.stops[stop].x, line.top, line.bottom};
    }

    TextCaretPosition FindNearestCaret(const TextCaretMap& map, Float2 point) noexcept
    {
        if (map.lines.empty())
        {
            return {};
        }
        return FindNearestCaretInLine(map, FindNearestLine(map, point.y), point.x);
    }

    uint32_t FindCharacterAt(const TextCaretMap& map, Float2 point) noexcept
    {
        if (map.lines.empty())
        {
            return 0;
        }
        const TextCaretLine& line = map.lines[FindNearestLine(map, point.y)];
        uint32_t character = line.first;
        // 行の最後の stop は字の終わりで、そこから始まる字は無いので、調べない。
        for (uint32_t stop = line.first + 1; stop < line.last && map.stops[stop].x <= point.x; ++stop)
        {
            character = stop;
        }
        return map.stops[character].offset;
    }

    uint32_t FindCaretLine(const TextCaretMap& map, TextCaretPosition position) noexcept
    {
        return FindLineOfStop(map, FindStop(map, position));
    }

    TextCaretPosition FindNearestCaretInLine(const TextCaretMap& map, uint32_t line, float x) noexcept
    {
        const TextCaretLine& target = map.lines[line];
        uint32_t nearest = target.first;
        for (uint32_t stop = target.first + 1; stop <= target.last; ++stop)
        {
            if (std::abs(map.stops[stop].x - x) <= std::abs(map.stops[nearest].x - x))
            {
                nearest = stop;
            }
        }
        const uint32_t offset = map.stops[nearest].offset;
        // 改行で終わる行は、次の行の頭と位置が違うので、折り返しの行だけが真になる。
        const bool at_line_end = nearest == target.last && line + 1 < static_cast<uint32_t>(map.lines.size()) &&
                                 map.stops[map.lines[line + 1].first].offset == offset;
        return {offset, at_line_end};
    }
}

#pragma once

#include <cstdint>
#include <initializer_list>
#include <vector>

#include "Asset/Font/TextCaretMap.h"

// 字の位置の表。フォントを使わずに、行と横の位置を手で決める。
namespace TestCaretMaps
{
    using Stops = std::vector<SDEngine::Asset::TextCaretStop>;

    // 1 行の高さは 20 で、一番下の行の下が 0。
    [[nodiscard]] inline SDEngine::Asset::TextCaretMap Make(std::initializer_list<Stops> lines)
    {
        SDEngine::Asset::TextCaretMap map;
        float top = static_cast<float>(lines.size()) * 20.0f;
        for (const Stops& stops : lines)
        {
            const uint32_t first = static_cast<uint32_t>(map.stops.size());
            map.stops.insert(map.stops.end(), stops.begin(), stops.end());
            const uint32_t last = static_cast<uint32_t>(map.stops.size()) - 1;
            map.lines.push_back({first, last, top, top - 20.0f});
            top -= 20.0f;
        }
        return map;
    }

    // 「abc」と「de」を改行で分けたもの。
    [[nodiscard]] inline SDEngine::Asset::TextCaretMap Newline()
    {
        return Make({{{0, 0}, {1, 10}, {2, 20}, {3, 30}}, {{4, 0}, {5, 10}, {6, 20}}});
    }

    // 「abcd」が 2 字で折り返したもの。位置 2 が、両方の行にある。
    [[nodiscard]] inline SDEngine::Asset::TextCaretMap Wrapped()
    {
        return Make({{{0, 0}, {1, 10}, {2, 20}}, {{2, 0}, {3, 10}, {4, 20}}});
    }

    // 「a」と「bc」を改行で分けたもの。位置 1 の x が、位置 3 と 4 のちょうど中間にある。
    [[nodiscard]] inline SDEngine::Asset::TextCaretMap Between()
    {
        return Make({{{0, 0}, {1, 15}}, {{2, 0}, {3, 10}, {4, 20}}});
    }
}

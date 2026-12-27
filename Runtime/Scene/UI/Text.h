#pragma once

#include <cstdint>
#include <string>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    enum class TextHorizontalAlignment : int32_t
    {
        Left = 0,
        Center = 1,
        Right = 2,
    };

    enum class TextVerticalAlignment : int32_t
    {
        Top = 0,
        Middle = 1,
        Bottom = 2,
    };

    // 四角からはみ出す字の扱い。Ellipsis は、切った行の終わりに「…」を付ける。
    enum class TextOverflow : int32_t
    {
        Overflow = 0,
        Truncate = 1,
        Ellipsis = 2,
    };

    // Rect Transform の四角に、文字を描く。
    struct Text
    {
        bool enabled = true;
        // UTF-8。改行は \n。
        std::string text;
        // 空なら、内蔵のフォントを使う。
        AssetRef font;
        // 単位は UI の単位。
        float font_size = 14.0f;
        // リニア。
        Color color{1.0f, 1.0f, 1.0f, 1.0f};
        TextHorizontalAlignment horizontal_alignment = TextHorizontalAlignment::Left;
        TextVerticalAlignment vertical_alignment = TextVerticalAlignment::Top;
        // 四角の幅で、次の行へ送る。
        bool wrap = true;
        TextOverflow overflow = TextOverflow::Overflow;
        // 行の高さに掛ける値。
        float line_spacing = 1.0f;
        // 入力の当たり判定に使うか。描画には使わない。
        bool raycast_target = true;
    };
}

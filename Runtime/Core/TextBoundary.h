#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace SDEngine
{
    // 位置は、どれも UTF-8 のバイトの位置。
    struct TextRange
    {
        uint32_t begin = 0;
        uint32_t end = 0;
        [[nodiscard]] bool operator==(const TextRange&) const = default;
    };

    // ここでの「字」は見た目の 1 字。結合文字の付いた字も、つないだ絵文字も 1 字になる。
    // 端では、端のまま。終わりを超えた offset は、終わりとみなす。
    // offset が字の途中なら、次はその字の終わり、前はその字の頭を返す。
    // 呼ぶたびに文字列の全体を調べる。毎フレーム呼ばず、編集したときにだけ呼ぶ。
    [[nodiscard]] uint32_t FindNextCharacter(std::string_view text, uint32_t offset);
    [[nodiscard]] uint32_t FindPreviousCharacter(std::string_view text, uint32_t offset);

    // 0 と終わりを含む、全部の区切り。空の文字列は 0 の 1 つ。boundaries の中身は捨てる。
    void FindCharacterBoundaries(std::string_view text, std::vector<uint32_t>& boundaries);

    // offset の字を含む語。終わりか、終わりを超えたら、最後の語。空の文字列は 0〜0。
    [[nodiscard]] TextRange FindWord(std::string_view text, uint32_t offset);

    // offset から始まる Unicode の 1 文字の終わり。結合文字は別の 1 文字になる。offset は終わりより前であること。
    [[nodiscard]] uint32_t FindCodePointEnd(std::string_view text, uint32_t offset) noexcept;
}

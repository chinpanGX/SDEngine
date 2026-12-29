#pragma once

#include <string>
#include <string_view>

namespace SDEngine
{
    // Windows のクリップボードの文字。文字は UTF-8 で、改行は \n。
    // クリップボードを開けないときと、文字が入っていないときは空。
    [[nodiscard]] std::string ReadClipboardText();

    // クリップボードを開けないときと、メモリを確保できないときは偽。そのときは、前の中身を変えない。
    bool WriteClipboardText(std::string_view text);
}

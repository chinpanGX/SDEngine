#pragma once

#include <string>
#include <string_view>

namespace SDEngine
{
    // UTF-8 と UTF-16 の変換（D-ENG-21）。
    // UTF-16 しか受けない API（DX12 の SetName、DXGI、DXC、DirectXTex など）を呼ぶ所でだけ使う。
    // 不正な並びは U+FFFD に置き換える。ログやデバッグ名に使う文字列で、失敗にするほどではないため。
    [[nodiscard]] std::wstring ToWide(std::string_view utf8);
    [[nodiscard]] std::string ToUtf8(std::wstring_view utf16);
}

#pragma once

#include <functional>
#include <string_view>

namespace SDEngine
{
    // 文字列をキーにする unordered_map のための透過的ハッシュ（D-ENG-30）。
    // std::unordered_map<std::string, T, SDEngine::StringHash, std::equal_to<>> と書く。
    // find() に string_view を渡しても、std::string を作らずに検索できる。
    // 標準の std::hash<std::string> のままだと、検索のたびに確保が起きる。
    struct StringHash
    {
        using is_transparent = void;

        // size_t は変数ではなく、標準のハッシュが決めた戻り値の型なので、そのまま使う。
        [[nodiscard]] size_t operator()(std::string_view text) const noexcept
        {
            return std::hash<std::string_view>{}(text);
        }
    };
}

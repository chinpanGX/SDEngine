#pragma once

#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include <ryml.hpp>

// プロジェクトの設定のアセット（Assets/Settings/*.asset）を読む関数が共通で使う、YAML の小さい関数。
// rapidyaml の例外は捕まえない。設定ごとにエラーの型が違うので、呼ぶ側が捕まえて変える。
namespace SDEngine::Asset
{
    [[nodiscard]] c4::csubstr ToSubstr(std::string_view text);

    // %YAML、%TAG の行と、--- !u!13 &1 のような区切りを除いた、最初のドキュメントの本文。
    [[nodiscard]] std::string ExtractBody(std::string_view text);

    // 空の値（Unity は "negativeButton: " と書く）と、無い項目は空の文字列。
    [[nodiscard]] std::string_view GetText(c4::yml::ConstNodeRef map, std::string_view key);

    // 値が辞書か並び。
    [[nodiscard]] bool IsContainer(c4::yml::ConstNodeRef map, std::string_view key);

    // 項目が無いときと、値が空のときは fallback。辞書か並びのときと、有限の数として読めないときは空。
    [[nodiscard]] std::optional<float> ReadFloat(c4::yml::ConstNodeRef map, std::string_view key, float fallback);

    // 空の値と、無い項目は 0。数として読めないときは空。nan と inf は数として返す。
    template <typename T> [[nodiscard]] std::optional<T> ReadNumber(c4::yml::ConstNodeRef map, std::string_view key)
    {
        const std::string_view text = GetText(map, key);
        T value{};
        if (text.empty())
        {
            return value;
        }
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end != text.data() + text.size())
        {
            return std::nullopt;
        }
        return value;
    }
}

#pragma once

#include <string>
#include <string_view>

namespace SDEngine
{
    // C++ のメンバ名（snake_case）を、型情報のフィールド名（camelCase）にする。
    // 型情報の名前は Unity のシリアライズ名から m_ を除いたもの（D-ENG-61 (7)）なので、
    // C++ のメンバ名は、この変換でその名前になるものを選ぶ。
    [[nodiscard]] constexpr std::string ToCamelCase(std::string_view snake_case)
    {
        std::string result;
        result.reserve(snake_case.size());
        bool upper_next = false;
        for (const char c : snake_case)
        {
            if (c == '_')
            {
                // 先頭の _ は大文字にしない
                upper_next = !result.empty();
                continue;
            }
            if (upper_next && c >= 'a' && c <= 'z')
            {
                result.push_back(static_cast<char>(c - 'a' + 'A'));
            }
            else
            {
                result.push_back(c);
            }
            upper_next = false;
        }
        return result;
    }

    // 型情報のフィールド名を、YAML の項目の名前にする（spotAngle -> m_SpotAngle。D-ENG-59 (C)）。
    // 変換の表は手で持たない。
    [[nodiscard]] constexpr std::string ToYamlName(std::string_view field_name)
    {
        std::string result = "m_";
        result.reserve(field_name.size() + 2);
        bool first = true;
        for (const char c : field_name)
        {
            if (first && c >= 'a' && c <= 'z')
            {
                result.push_back(static_cast<char>(c - 'a' + 'A'));
            }
            else
            {
                result.push_back(c);
            }
            first = false;
        }
        return result;
    }
}

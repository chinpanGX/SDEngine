#pragma once

#include <concepts>
#include <string>
#include <string_view>
#include <utility>

#include <nlohmann/json_fwd.hpp>

#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Result.h"

namespace SDEngine::Scene
{
    namespace Detail
    {
        // 同じ名前の項目が 2 つあれば、先のものを残す。外側がオブジェクトでなければ失敗。
        [[nodiscard]] Result<nlohmann::json, std::string> ParseJsonObject(std::string_view text);
        // 書けない値（NaN、無限大）があれば、その項目の名前を理由に入れて失敗にする。
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> StructToJson(const StructInfo& info,
                                                                               const void* value);
        // 失敗したとき、value は途中まで書き換わっている。呼ぶ側が写しを渡す。
        [[nodiscard]] Result<void, std::string> StructFromJson(const StructInfo& info, void* value,
                                                               const nlohmann::json& json);
        [[nodiscard]] Result<std::string, std::string> StructToText(const StructInfo& info, const void* value);
        [[nodiscard]] Result<void, std::string> StructFromText(const StructInfo& info, void* value,
                                                               std::string_view text);
    }

    // Unity の JsonUtility に当たる。SDENGINE_STRUCT で登録した構造体だけを使える。どのスレッドからも呼べる。
    // 失敗の理由は、日本語の文で返す。ログは出さない。
    // JSON の形は Unity の JsonUtility と同じ。通信とシーンの JSON の形とは違う。
    // enum は整数で書く。並びを変えたり、途中に足したりすると、前に書いた JSON の意味が変わる。
    // 失敗になる JSON: 値の種類が違う、整数の範囲の外、整数に小数、enum に名前の文字列、参照でない項目に null。
    class JsonUtility
    {
      public:
        // 空白の無い JSON にする。NaN か無限大があれば失敗。文字列は、途中に \0 があれば、その前までを書く。
        template <typename T>
            requires ReflectedStruct<T>
        [[nodiscard]] static Result<std::string, std::string> ToJson(const T& value)
        {
            return Detail::StructToText(ReflectStructInfo(&value), &value);
        }

        // JSON に無い項目は、T の初めの値のまま。知らない項目は無視する。
        template <typename T>
            requires ReflectedStruct<T> && std::default_initializable<T>
        [[nodiscard]] static Result<T, std::string> FromJson(std::string_view text)
        {
            T value{};
            if (auto result = Detail::StructFromText(ReflectStructInfo(&value), &value, text); !result)
            {
                return std::unexpected(std::move(result.error()));
            }
            return value;
        }

        // JSON に無い項目は、今の値のまま。リストは、JSON の要素だけになる。失敗したとき、value は変わらない。
        template <typename T>
            requires ReflectedStruct<T>
        [[nodiscard]] static Result<void, std::string> FromJsonOverwrite(std::string_view text, T& value)
        {
            T copy = value;
            if (auto result = Detail::StructFromText(ReflectStructInfo(&copy), &copy, text); !result)
            {
                return result;
            }
            value = std::move(copy);
            return {};
        }
    };
}

#pragma once

#include <vector>

// リストと構造体の JSON は、要素の型ごとに JSON を組み立てるので、json の全体が要る。
// 公開ヘッダは json_fwd だけを読む決まり（D-ENG-35）なので、FieldJson.h から分けた。
// 読むのは Reflect.h（登録を書く .cpp。どのライブラリも pch.h で json.hpp
// を読んでいる）と、リストと構造体を直接扱うコードだけ。
#include <nlohmann/json.hpp>

#include "Core/Reflection/FieldJson.h"

namespace SDEngine
{
    // 構造体。SDENGINE_STRUCT に書いたフィールドを、名前から値へのオブジェクトにする。
    // 未知の名前は無視し、書いていないフィールドは今の値のまま（メッセージの受け手の決まり）。失敗したときは out
    // を変えない。
    template <typename T>
        requires ReflectedStruct<T>
    [[nodiscard]] nlohmann::json FieldToJson(const T& value)
    {
        return ReflectStructInfo(&value).ToJson(&value);
    }

    template <typename T>
        requires ReflectedStruct<T>
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, T& out)
    {
        T copy = out;
        if (const auto result = ReflectStructInfo(&copy).FromJson(&copy, json); !result)
        {
            return result;
        }
        out = std::move(copy);
        return {};
    }

    // リスト。要素は FieldToJson / FieldFromJson で書く。
    template <typename T>
        requires FieldValue<T>
    [[nodiscard]] nlohmann::json FieldToJson(const std::vector<T>& value)
    {
        nlohmann::json array = nlohmann::json::array();
        for (const T& element : value)
        {
            array.push_back(FieldToJson(element));
        }
        return array;
    }

    // 要素が 1 つでも読めなければ BadValue などで断り、out を変えない。
    template <typename T>
        requires FieldValue<T>
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, std::vector<T>& out)
    {
        if (!json.is_array())
        {
            return std::unexpected(FieldError::BadValue);
        }
        std::vector<T> result;
        result.reserve(json.size());
        for (const nlohmann::json& item : json)
        {
            T element{};
            if (const auto read = FieldFromJson(item, element); !read)
            {
                return read;
            }
            result.push_back(std::move(element));
        }
        out = std::move(result);
        return {};
    }
}

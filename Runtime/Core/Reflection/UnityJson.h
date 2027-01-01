#pragma once

#include <concepts>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// 項目を登録した順に並べるので、ordered_json の全体が要る。読むのは Reflect.h（登録を書く .cpp）と、
// この形の JSON を直接扱うコードだけ。
#include <nlohmann/json.hpp>

#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"

// Unity の JsonUtility と同じ形の JSON。通信とシーンの形（FieldToJson、FieldFromJson）とは、次が違う。
// ベクトル、回転、色は {"x":1.0,"y":2.0} の形。enum は元の整数。float は double に直した値。
// NaN と無限大は書かずに失敗にする。項目は登録した順に並ぶ。
namespace SDEngine
{
    // 失敗の値は、書けない項目の名前。入れ子は "player.speed" の形。
    [[nodiscard]] Result<nlohmann::ordered_json, std::string> StructToUnityJson(const StructInfo& info,
                                                                                const void* value);
    // json にある項目だけを読む。知らない名前は無視する。失敗の値は、合わない項目の名前。json
    // がオブジェクトでなければ空。失敗したとき、value は途中まで書き換わっている。
    [[nodiscard]] Result<void, std::string> StructFromUnityJson(const StructInfo& info, void* value,
                                                                const nlohmann::json& json);

    namespace UnityJsonDetail
    {
        // 通信の形と違う形で読み書きする型。
        template <typename T>
        concept Leaf = std::same_as<T, float> || std::same_as<T, double> || std::same_as<T, std::string> ||
                       std::same_as<T, Vector2> || std::same_as<T, Vector3> || std::same_as<T, Vector4> ||
                       std::same_as<T, Quaternion> || std::same_as<T, Color> || std::same_as<T, Curve> ||
                       std::same_as<T, Gradient>;

        template <typename T> inline constexpr bool IS_VECTOR = false;
        template <typename T> inline constexpr bool IS_VECTOR<std::vector<T>> = true;

        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(float value);
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(double value);
        // 途中に \0 があれば、その前までを書く。
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(const std::string& value);
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(const Vector2& value);
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(const Vector3& value);
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(const Vector4& value);
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(const Quaternion& value);
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(const Color& value);
        // 形は通信と同じ。中に NaN か無限大があれば失敗にする。書けたのに読めない JSON を作らないため。
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(const Curve& value);
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> LeafToJson(const Gradient& value);

        // 失敗したときは out を変えない。ベクトル、回転、色は、JSON にある成分だけを読む。
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, float& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, double& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, std::string& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, Vector2& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, Vector3& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, Vector4& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, Quaternion& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, Color& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, Curve& out);
        [[nodiscard]] Result<void, std::string> LeafFromJson(const nlohmann::json& json, Gradient& out);
    }

    // 失敗の値は、書けない項目の名前。値そのものが書けなければ空。
    template <typename T>
        requires FieldValue<T>
    [[nodiscard]] Result<nlohmann::ordered_json, std::string> ToUnityJson(const T& value)
    {
        if constexpr (UnityJsonDetail::Leaf<T>)
        {
            return UnityJsonDetail::LeafToJson(value);
        }
        else if constexpr (ReflectedEnum<T>)
        {
            // 名前に直さない。登録に無い値も、そのまま書けるようにするため。
            return nlohmann::ordered_json(std::to_underlying(value));
        }
        else if constexpr (ReflectedStruct<T>)
        {
            return StructToUnityJson(ReflectStructInfo(&value), &value);
        }
        else if constexpr (UnityJsonDetail::IS_VECTOR<T>)
        {
            nlohmann::ordered_json array = nlohmann::ordered_json::array();
            for (const typename T::value_type& element : value)
            {
                auto written = ToUnityJson(element);
                if (!written)
                {
                    return written;
                }
                array.push_back(std::move(*written));
            }
            return array;
        }
        else
        {
            return nlohmann::ordered_json(FieldToJson(value));
        }
    }

    // 失敗の値は、合わない項目の名前。値そのものが合わなければ空。
    // 構造体は、失敗したとき、out が途中まで書き換わっている。ほかの型は、失敗したときに out を変えない。
    template <typename T>
        requires FieldValue<T>
    [[nodiscard]] Result<void, std::string> FromUnityJson(const nlohmann::json& json, T& out)
    {
        if constexpr (UnityJsonDetail::Leaf<T>)
        {
            return UnityJsonDetail::LeafFromJson(json, out);
        }
        else if constexpr (ReflectedEnum<T>)
        {
            using Underlying = std::underlying_type_t<T>;
            if (json.is_number_unsigned())
            {
                const uint64_t number = json.get<uint64_t>();
                if (!std::in_range<Underlying>(number))
                {
                    return std::unexpected(std::string{});
                }
                out = static_cast<T>(static_cast<Underlying>(number));
                return {};
            }
            if (json.is_number_integer())
            {
                const int64_t number = json.get<int64_t>();
                if (!std::in_range<Underlying>(number))
                {
                    return std::unexpected(std::string{});
                }
                out = static_cast<T>(static_cast<Underlying>(number));
                return {};
            }
            return std::unexpected(std::string{});
        }
        else if constexpr (ReflectedStruct<T>)
        {
            return StructFromUnityJson(ReflectStructInfo(&out), &out, json);
        }
        else if constexpr (UnityJsonDetail::IS_VECTOR<T>)
        {
            if (!json.is_array())
            {
                return std::unexpected(std::string{});
            }
            T result;
            result.reserve(json.size());
            for (const nlohmann::json& item : json)
            {
                // 前の要素を使い回さない。無い項目を、要素の型の初めの値にするため。
                typename T::value_type element{};
                if (auto read = FromUnityJson(item, element); !read)
                {
                    return read;
                }
                result.push_back(std::move(element));
            }
            out = std::move(result);
            return {};
        }
        else
        {
            if (!FieldFromJson(json, out))
            {
                return std::unexpected(std::string{});
            }
            return {};
        }
    }
}

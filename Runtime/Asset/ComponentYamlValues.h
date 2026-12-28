#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>
#include <ryml.hpp>

#include "Asset/ComponentYaml.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Result.h"

// コンポーネントの YAML の、値 1 つの読み書き。Asset の .cpp だけが読む（rapidyaml の型を引数に使うため）。
namespace SDEngine::Asset
{
    inline constexpr std::array<std::string_view, 4> KEYS_COLOR = {"r", "g", "b", "a"};

    // フィールドの型で分けて、値 1 つを書く、読む。定義は ComponentYaml.cpp。
    [[nodiscard]] Result<std::string, FieldError> ValueToYaml(const FieldInfo& field, const nlohmann::json& json,
                                                              const YamlEntityIds& entity_ids);
    [[nodiscard]] Result<nlohmann::json, FieldError> ValueFromYaml(const FieldInfo& field, c4::yml::ConstNodeRef node,
                                                                   const YamlEntityIds& entity_ids);

    // 曲線、色の変化、構造体。どれも 1 行の {...} で書く。辞書に知らない項目があれば断る。
    // 曲線は、無い m_Curve を点なし、無い m_PreInfinity と m_PostInfinity を 2 として読む。
    [[nodiscard]] Result<std::string, FieldError> CurveToYaml(const nlohmann::json& json);
    [[nodiscard]] Result<nlohmann::json, FieldError> CurveFromYaml(c4::yml::ConstNodeRef node);
    // 色の変化は、使わない点も 0 で書き、いつも 27 個の項目を持つ。項目が欠けたものは断る。
    [[nodiscard]] Result<std::string, FieldError> GradientToYaml(const nlohmann::json& json);
    [[nodiscard]] Result<nlohmann::json, FieldError> GradientFromYaml(c4::yml::ConstNodeRef node);
    // 構造体の中の参照のために、entity_ids をそのまま渡す。
    // 読むときに無い項目は、構造体の既定値にする。コンポーネントの項目の既定値は使わない。
    [[nodiscard]] Result<std::string, FieldError> StructToYaml(const StructInfo& info, const nlohmann::json& json,
                                                               const YamlEntityIds& entity_ids);
    [[nodiscard]] Result<nlohmann::json, FieldError> StructFromYaml(const StructInfo& info, c4::yml::ConstNodeRef node,
                                                                    const YamlEntityIds& entity_ids);

    // 読み戻すと同じ値になる最短の 10 進表記。
    [[nodiscard]] Result<std::string, FieldError> FloatToYaml(const nlohmann::json& json);
    // 数だけの配列を、`{x: , y: }` のような YAML の flow のマップにする。
    [[nodiscard]] Result<std::string, FieldError> FloatsToYaml(const nlohmann::json& json,
                                                               std::span<const std::string_view> keys);
    [[nodiscard]] Result<nlohmann::json, FieldError> FloatsFromYaml(c4::yml::ConstNodeRef node,
                                                                    std::span<const std::string_view> keys);
    // flow のマップの 1 つの数。
    [[nodiscard]] std::optional<float> ChildFloat(c4::yml::ConstNodeRef node, std::string_view key);
    [[nodiscard]] std::optional<int64_t> ChildInt(c4::yml::ConstNodeRef node, std::string_view key);

    template <typename T> [[nodiscard]] std::optional<T> ParseNumber(c4::csubstr text)
    {
        T value{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (text.empty() || error != std::errc{} || end != text.data() + text.size())
        {
            return std::nullopt;
        }
        return value;
    }
}

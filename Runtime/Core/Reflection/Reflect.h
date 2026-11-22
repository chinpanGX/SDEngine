#pragma once

#include <concepts>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Core/Assert.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/FieldName.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"

namespace SDEngine
{
    // SDENGINE_FIELD の第 2 引数以降（指示付き初期化で書く: .min = 0.0f, .tooltip = "明るさ"）。
    // FieldMeta と同じ並びに、条件と参照の指定を足したもの。順番を変えると指示付き初期化が通らない。
    struct FieldOptions
    {
        std::optional<float> min;
        std::optional<float> max;
        std::optional<FieldRange> range;
        std::string tooltip;
        std::string header;
        bool hide_in_inspector = false;
        bool hdr = false;
        bool show_alpha = false;
        std::string unit;
        std::optional<float> step;
        std::optional<FieldCondition> visible_if;
        std::optional<FieldCondition> enabled_if;
        // AssetRef のフィールドのアセットの種類。
        std::string asset_type;
        // EntityRef のフィールドで、持っていてほしいコンポーネントの型名。
        std::vector<std::string> required_components;
    };

    // enum の名前の並び（"Off, On" の形）を分ける。
    [[nodiscard]] std::vector<std::string> SplitEnumNames(std::string_view names);

    // 値は、宣言の順に 0 から振って C++ で明示した値をそのまま使う（D-ENG-62 (1)）。
    template <typename E>
        requires std::is_enum_v<E>
    [[nodiscard]] EnumInfo MakeEnumInfo(std::string_view type_name, std::string_view names, std::span<const E> values)
    {
        const std::vector<std::string> split = SplitEnumNames(names);
        Check(split.size() == values.size(), "SDENGINE_ENUM の名前と値の数が合わない");
        EnumInfo info;
        info.name = std::string(type_name);
        for (const auto& [index, name] : std::views::enumerate(split))
        {
            info.values.push_back(
                EnumValueInfo{name, static_cast<int32_t>(std::to_underlying(values[static_cast<uint32_t>(index)]))});
        }
        return info;
    }

    template <typename Self, typename Member>
        requires FieldValue<Member>
    [[nodiscard]] FieldInfo MakeField(std::string_view member_name, Member Self::* member, FieldOptions options)
    {
        FieldInfo info;
        info.name = ToCamelCase(member_name);
        info.type = FieldTraits<Member>::TYPE;
        if constexpr (ReflectedEnum<Member>)
        {
            info.enum_name = ReflectEnumInfo(Member{}).name;
        }
        if constexpr (std::same_as<Member, AssetRef>)
        {
            info.ref = RefInfo{.kind = RefKind::Asset, .asset_type = std::move(options.asset_type), .required_components = {}};
        }
        else if constexpr (std::same_as<Member, EntityRef>)
        {
            info.ref = RefInfo{
                .kind = RefKind::Entity, .asset_type = {}, .required_components = std::move(options.required_components)};
        }
        info.default_value = [member]() { return FieldToJson(Self{}.*member); };
        info.meta = FieldMeta{
            .min = options.min,
            .max = options.max,
            .range = options.range,
            .tooltip = std::move(options.tooltip),
            .header = std::move(options.header),
            .hide_in_inspector = options.hide_in_inspector,
            .hdr = options.hdr,
            .show_alpha = options.show_alpha,
            .unit = std::move(options.unit),
            .step = options.step,
        };
        info.visible_if = std::move(options.visible_if);
        info.enabled_if = std::move(options.enabled_if);
        info.read = [member](const void* component) {
            return FieldToJson(static_cast<const Self*>(component)->*member);
        };
        info.write = [member](void* component, const nlohmann::json& value) {
            return FieldFromJson(value, static_cast<Self*>(component)->*member);
        };
        return info;
    }
}

#define SDENGINE_DETAIL_CONCAT_INNER(a, b) a##b
#define SDENGINE_DETAIL_CONCAT(a, b) SDENGINE_DETAIL_CONCAT_INNER(a, b)

// コンポーネントのフィールドを 1 つ書く。SDENGINE_COMPONENT の引数の中だけで使う。
// 第 1 引数は C++ のメンバ名（snake_case）。第 2 引数以降は FieldOptions の指示付き初期化。
// 型情報の名前は ToCamelCase で作り、名前は 1 か所にだけ書く（D-ECS-05）。
#define SDENGINE_FIELD(member, ...) \
    ::SDEngine::MakeField<SdSelf>(#member, &SdSelf::member, ::SDEngine::FieldOptions{__VA_ARGS__})

// 列挙型を型情報に登録する。列挙型のある名前空間に書き、.cpp に 1 回だけ置く（ヘッダに置くと翻訳単位ごとに登録される）。
// 値は列挙子の値をそのまま使う。
#define SDENGINE_ENUM(Type, ...)                                                                                  \
    [[maybe_unused]] inline const ::SDEngine::EnumInfo& ReflectEnumInfo(Type)                                     \
    {                                                                                                             \
        static const ::SDEngine::EnumInfo info = []() {                                                           \
            using enum Type;                                                                                      \
            constexpr Type values[] = {__VA_ARGS__};                                                              \
            return ::SDEngine::MakeEnumInfo<Type>(#Type, #__VA_ARGS__, std::span<const Type>(values));            \
        }();                                                                                                      \
        return info;                                                                                              \
    }                                                                                                             \
    namespace                                                                                                     \
    {                                                                                                             \
        [[maybe_unused]] const bool SDENGINE_DETAIL_CONCAT(sd_enum_registration_, __COUNTER__) =                  \
            (::SDEngine::TypeRegistry::Get().RegisterEnum(ReflectEnumInfo(Type{})), true);                        \
    }

#pragma once

#include <concepts>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "Core/Assert.h"
#include "Core/MacroConcat.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/FieldJsonCollections.h"
#include "Core/Reflection/FieldName.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/Reflection/UnityJson.h"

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
        bool multiline = false;
        std::string unit;
        std::optional<float> step;
        std::vector<std::string> enum_labels;
        // Inspector のラベル。空なら名前から作る（Nicify）。規則で作れない名前だけに与える。
        std::string display_name;
        std::optional<FieldCondition> visible_if;
        std::optional<FieldCondition> enabled_if;
        // AssetRef のフィールドのアセットの種類。
        std::string asset_type;
        // EntityRef のフィールドで、持っていてほしいコンポーネントの型名。
        std::vector<std::string> required_components;
        // 既定の値のときは、シーンのファイルに書かない。
        bool omit_default = false;
    };

    // enum の名前の並び（"Off, On" の形）を分ける。
    [[nodiscard]] std::vector<std::string> SplitEnumNames(std::string_view names);

    // 値は、宣言の順に 0 から振って C++ で明示した値をそのまま使う。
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

    // JSON のままのフィールドと double は、メッセージと構造体だけで使える（リストの要素も同じ）。
    template <typename T>
    struct IsStructOnlyField : std::bool_constant<std::same_as<T, nlohmann::json> || std::same_as<T, double>>
    {
    };

    template <typename T> struct IsStructOnlyField<std::vector<T>> : IsStructOnlyField<T>
    {
    };

    template <typename T> struct IsStdVector : std::false_type
    {
    };

    template <typename T> struct IsStdVector<std::vector<T>> : std::true_type
    {
        using Element = T;
    };

    // 参照のリスト。要素の参照の種類（アセットの種類、持っていてほしいコンポーネント）は、フィールドの指定から決める。
    template <typename T> struct IsAssetRefList : std::false_type
    {
    };

    template <> struct IsAssetRefList<std::vector<AssetRef>> : std::true_type
    {
    };

    template <typename T> struct IsEntityRefList : std::false_type
    {
    };

    template <> struct IsEntityRefList<std::vector<EntityRef>> : std::true_type
    {
    };

    // 名前を持たない、型だけの FieldInfo。リストの要素に使う。
    template <typename T>
        requires FieldValue<T>
    [[nodiscard]] FieldInfo MakeValueInfo()
    {
        FieldInfo info;
        info.type = FieldTraits<T>::TYPE;
        if constexpr (ReflectedEnum<T>)
        {
            info.enum_name = ReflectEnumInfo(T{}).name;
        }
        if constexpr (ReflectedStruct<T>)
        {
            info.struct_name = ReflectStructInfo(static_cast<const T*>(nullptr)).name;
        }
        if constexpr (std::same_as<T, AssetRef>)
        {
            info.ref = RefInfo{.kind = RefKind::Asset, .asset_type = {}, .required_components = {}};
        }
        else if constexpr (std::same_as<T, EntityRef>)
        {
            info.ref = RefInfo{.kind = RefKind::Entity, .asset_type = {}, .required_components = {}};
        }
        if constexpr (IsStdVector<T>::value)
        {
            info.element = std::make_shared<const FieldInfo>(MakeValueInfo<typename IsStdVector<T>::Element>());
        }
        info.default_value = []() { return FieldToJson(T{}); };
        info.read = [](const void* value) { return FieldToJson(*static_cast<const T*>(value)); };
        info.write = [](void* value, const nlohmann::json& json) {
            return FieldFromJson(json, *static_cast<T*>(value));
        };
        return info;
    }

    // AllowJson は、フィールドが JSON のままの値（FieldType::Json）と double を持ってよいか。メッセージと構造体だけ
    // true。 Owner は、メンバを宣言した型。基底のメンバを、派生した型のフィールドとして登録できる。
    template <typename Self, bool AllowJson, typename Owner, typename Member>
        requires FieldValue<Member> && std::derived_from<Self, Owner>
    [[nodiscard]] FieldInfo MakeField(std::string_view member_name, Member Owner::* member, FieldOptions options)
    {
        static_assert(
            AllowJson || !IsStructOnlyField<Member>::value,
            "JSON のままのフィールドと double は、メッセージと構造体だけで使える（コンポーネントでは使えない）");
        FieldInfo info = MakeValueInfo<Member>();
        info.name = ToCamelCase(member_name);
        if constexpr (std::same_as<Member, AssetRef>)
        {
            info.ref =
                RefInfo{.kind = RefKind::Asset, .asset_type = std::move(options.asset_type), .required_components = {}};
        }
        else if constexpr (std::same_as<Member, EntityRef>)
        {
            info.ref = RefInfo{.kind = RefKind::Entity,
                               .asset_type = {},
                               .required_components = std::move(options.required_components)};
        }
        if constexpr (IsAssetRefList<Member>::value)
        {
            FieldInfo element = *info.element;
            element.ref->asset_type = std::move(options.asset_type);
            info.element = std::make_shared<const FieldInfo>(std::move(element));
        }
        else if constexpr (IsEntityRefList<Member>::value)
        {
            FieldInfo element = *info.element;
            element.ref->required_components = std::move(options.required_components);
            info.element = std::make_shared<const FieldInfo>(std::move(element));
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
            .multiline = options.multiline,
            .unit = std::move(options.unit),
            .step = options.step,
            .enum_labels = std::move(options.enum_labels),
            .display_name = std::move(options.display_name),
            .omit_default = options.omit_default,
        };
        info.visible_if = std::move(options.visible_if);
        info.enabled_if = std::move(options.enabled_if);
        info.read = [member](const void* component) {
            return FieldToJson(static_cast<const Self*>(component)->*member);
        };
        info.write = [member](void* component, const nlohmann::json& value) {
            return FieldFromJson(value, static_cast<Self*>(component)->*member);
        };
        if constexpr (AllowJson)
        {
            info.read_unity = [member](const void* owner) {
                return ToUnityJson(static_cast<const Self*>(owner)->*member);
            };
            info.write_unity = [member](void* owner, const nlohmann::json& value) {
                return FromUnityJson(value, static_cast<Self*>(owner)->*member);
            };
        }
        return info;
    }
}

// コンポーネントのフィールドを 1 つ書く。SDENGINE_COMPONENT の引数の中だけで使う。
// 第 1 引数は C++ のメンバ名（snake_case）。第 2 引数以降は FieldOptions の指示付き初期化。
// 型情報の名前は ToCamelCase で作り、名前は 1 か所にだけ書く。
// SdSelf と SdAllowJson は、SDENGINE_COMPONENT、SDENGINE_MESSAGE、SDENGINE_STRUCT が、フィールドの並びの手前に作る。
#define SDENGINE_FIELD(member, ...)                                                                                    \
    ::SDEngine::MakeField<SdSelf, SdAllowJson>(#member, &SdSelf::member, ::SDEngine::FieldOptions{__VA_ARGS__})

// 列挙型を型情報に登録する。列挙型のある名前空間に書き、.cpp に 1
// 回だけ置く（ヘッダに置くと翻訳単位ごとに登録される）。 値は列挙子の値をそのまま使う。
#define SDENGINE_ENUM(Type, ...) [[maybe_unused]] inline SDENGINE_SHARED_ENUM(Type, __VA_ARGS__)

// SDENGINE_ENUM と同じ。違いは、関数が inline でないこと。ヘッダで ReflectEnumInfo を宣言した列挙型に使う。
// ほかの .cpp からも、その列挙型をフィールドにできる。1 つの .cpp に 1 回だけ書く。
#define SDENGINE_SHARED_ENUM(Type, ...)                                                                                \
    const ::SDEngine::EnumInfo& ReflectEnumInfo(Type)                                                                  \
    {                                                                                                                  \
        static const ::SDEngine::EnumInfo info = []() {                                                                \
            using enum Type;                                                                                           \
            constexpr Type values[] = {__VA_ARGS__};                                                                   \
            return ::SDEngine::MakeEnumInfo<Type>(#Type, #__VA_ARGS__, std::span<const Type>(values));                 \
        }();                                                                                                           \
        return info;                                                                                                   \
    }                                                                                                                  \
    namespace                                                                                                          \
    {                                                                                                                  \
        [[maybe_unused]] const bool SDENGINE_DETAIL_CONCAT(sd_enum_registration_, __COUNTER__) =                       \
            (::SDEngine::TypeRegistry::Get().RegisterEnum(ReflectEnumInfo(Type{})), true);                             \
    }

// 構造体を型情報に登録する（メッセージの本文の入れ子。FieldType::Struct）。構造体を使う SDENGINE_MESSAGE より前に、
// 構造体のある名前空間の .cpp に書く（SDENGINE_ENUM と同じ）。フィールドは SDENGINE_FIELD で並べる。
// 構造体は、集成体で、既定の構築とコピーができること。
#define SDENGINE_STRUCT(Type, ...) [[maybe_unused]] inline SDENGINE_SHARED_STRUCT(Type, __VA_ARGS__)

// SDENGINE_STRUCT と同じ。違いは、関数が inline でないこと。ヘッダで ReflectStructInfo を宣言した構造体に使う。
// ほかの .cpp からも、その構造体をフィールドにできる。1 つの .cpp に 1 回だけ書く。
#define SDENGINE_SHARED_STRUCT(Type, ...)                                                                              \
    const ::SDEngine::StructInfo& ReflectStructInfo(const Type*)                                                       \
    {                                                                                                                  \
        static const ::SDEngine::StructInfo info = []() {                                                              \
            using SdSelf = Type;                                                                                       \
            [[maybe_unused]] constexpr bool SdAllowJson = true;                                                        \
            return ::SDEngine::StructInfo{#Type, std::vector<::SDEngine::FieldInfo>{__VA_ARGS__}};                     \
        }();                                                                                                           \
        return info;                                                                                                   \
    }                                                                                                                  \
    namespace                                                                                                          \
    {                                                                                                                  \
        [[maybe_unused]] const bool SDENGINE_DETAIL_CONCAT(sd_struct_registration_, __COUNTER__) =                     \
            (::SDEngine::TypeRegistry::Get().RegisterStruct(ReflectStructInfo(static_cast<const Type*>(nullptr))),     \
             true);                                                                                                    \
    }
